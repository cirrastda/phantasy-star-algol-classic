import test from 'node:test';
import assert from 'node:assert/strict';
import fs from 'node:fs';
import { decodeZ80Instruction } from '../tools/recomp/z80/z80_decoder.mjs';
import { analyzeZ80Cfg } from '../tools/recomp/z80/z80_cfg.mjs';
import { extractZ80Vectors } from '../tools/recomp/vector_extractor.mjs';
import { emitZ80RecompCpp } from '../tools/recomp/codegen_cpp.mjs';

test('Z80 decoder accurately decodes instruction-by-instruction test vectors (base, ED, CB, DD/IX)', () => {
  // Real PS1 boot sequence: DI; IM 1; LD SP, 0xCB00; JR 0x0084; PUSH AF; IN A, (0xBF); JP 0x00FB; LD (0xFFFF), A
  const vectors = [
    { bytes: [0xf3], mnemonic: 'DI', length: 1, kind: 'normal' },
    { bytes: [0xed, 0x56], mnemonic: 'IM 1', length: 2, kind: 'normal' },
    { bytes: [0x31, 0x00, 0xcb], mnemonic: 'LD SP, 0xCB00', length: 3, kind: 'normal' },
    { bytes: [0x18, 0x7c], mnemonic: 'JR 0x007E', length: 2, kind: 'jump' },
    { bytes: [0xf5], mnemonic: 'PUSH AF', length: 1, kind: 'normal' },
    { bytes: [0xdb, 0xbf], mnemonic: 'IN A, (0xBF)', length: 2, kind: 'normal' },
    { bytes: [0xd3, 0xbf], mnemonic: 'OUT (0xBF), A', length: 2, kind: 'normal' },
    { bytes: [0xc3, 0xfb, 0x00], mnemonic: 'JP 0x00FB', length: 3, kind: 'jump' },
    { bytes: [0xcd, 0x00, 0x04], mnemonic: 'CALL 0x0400', length: 3, kind: 'call' },
    { bytes: [0xc9], mnemonic: 'RET', length: 1, kind: 'ret' },
    { bytes: [0xe9], mnemonic: 'JP (HL)', length: 1, kind: 'indirect_jump' },
    { bytes: [0xcb, 0x47], mnemonic: 'BIT 0, A', length: 2, kind: 'normal' },
    { bytes: [0xed, 0xb0], mnemonic: 'LDIR', length: 2, kind: 'normal' },
    { bytes: [0xdd, 0x21, 0x34, 0x12], mnemonic: 'LD IX, 0x1234', length: 4, kind: 'normal' },
    { bytes: [0x32, 0xff, 0xff], mnemonic: 'LD (0xFFFF), A', length: 3, kind: 'normal' },
  ];

  for (const v of vectors) {
    const insn = decodeZ80Instruction(Buffer.from(v.bytes), 0);
    assert.equal(insn.mnemonic, v.mnemonic, `Expected ${v.mnemonic}, got ${insn.mnemonic}`);
    assert.equal(insn.length, v.length);
    assert.equal(insn.kind, v.kind);
  }
});

test('Z80 CFG analyzer discovers blocks, Sega Mapper writes, and emits C++20 dispatch code', () => {
  const rom = Buffer.alloc(32768, 0x00);
  // 0x0000: DI; IM 1; LD SP, 0xCB00; CALL 0x0020; JP 0x0010
  Buffer.from([0xf3, 0xed, 0x56, 0x31, 0x00, 0xcb, 0xcd, 0x20, 0x00, 0xc3, 0x10, 0x00]).copy(rom, 0x0000);
  // 0x0010: HALT
  rom[0x0010] = 0x76;
  // 0x0020: LD A, 0x02; LD (0xFFFF), A; RET
  Buffer.from([0x3e, 0x02, 0x32, 0xff, 0xff, 0xc9]).copy(rom, 0x0020);
  // 0x0038: PUSH AF; IN A, (0xBF); POP AF; RET
  Buffer.from([0xf5, 0xdb, 0xbf, 0xf1, 0xc9]).copy(rom, 0x0038);
  // 0x0066: RETN
  Buffer.from([0xed, 0x45]).copy(rom, 0x0066);

  const cfg = analyzeZ80Cfg(rom);
  assert.ok(cfg.blockCount >= 5);
  assert.equal(cfg.mapperWrites.length, 1);
  assert.equal(cfg.mapperWrites[0].register, 0xffff);

  const vec = extractZ80Vectors(rom);
  const cpp = emitZ80RecompCpp('ps1', { title: 'Phantasy Star I', normalizedSha256: 'test' }, vec, cfg);
  assert.match(cpp, /inline bool dispatch\(Z80Context& ctx, SmsBus& bus, uint16_t targetPc\)/);
  assert.match(cpp, /case 0x0000u: block_0x0000\(ctx, bus\); return true;/);
  assert.match(cpp, /case 0x0038u: block_0x0038\(ctx, bus\); return true;/);
  assert.match(cpp, /bus\.fallbackStepZ80\(ctx\)/);
});

test('Z80 CFG analyzer parses real normalized Phantasy Star I ROM boot, IRQ and NMI routines', (t) => {
  const ps1Path = 'build/rom_pipeline/normalized_roms/ps1_pt_br.sms';
  if (!fs.existsSync(ps1Path)) {
    t.skip('Normalized PS1 ROM not present');
    return;
  }
  const buf = fs.readFileSync(ps1Path);
  const cfg = analyzeZ80Cfg(buf, { maxInstructions: 1500 });
  assert.equal(cfg.bankCount16KiB, 32);
  assert.ok(cfg.blockCount > 20, `Expected >20 CFG blocks in real PS1 ROM, got ${cfg.blockCount}`);
  assert.ok(cfg.instructionCount > 200);

  // Verify real PS1 reset block begins with DI; IM 1; LD SP, 0xCB00
  const resetBlock = cfg.blocks.find((b) => b.startPc === 0x0000);
  assert.ok(resetBlock);
  assert.equal(resetBlock.instructions[0].mnemonic, 'DI');
  assert.equal(resetBlock.instructions[1].mnemonic, 'IM 1');
  assert.equal(resetBlock.instructions[2].mnemonic, 'LD SP, 0xCB00');
});
