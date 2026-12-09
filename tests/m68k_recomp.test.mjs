import test from 'node:test';
import assert from 'node:assert/strict';
import fs from 'node:fs';
import { decodeM68kInstruction } from '../tools/recomp/m68k/m68k_decoder.mjs';
import { analyzeM68kCfg } from '../tools/recomp/m68k/m68k_cfg.mjs';
import { extractM68kVectors } from '../tools/recomp/vector_extractor.mjs';
import { emitM68kRecompCpp } from '../tools/recomp/codegen_cpp.mjs';

test('M68K decoder accurately decodes instruction-by-instruction test vectors (TMSS, VDP, branches, MOVEM)', () => {
  const vectors = [
    { hex: '103900a10001', mnemonic: 'MOVE.B ($00A10001).L, D0', length: 6, kind: 'normal' },
    { hex: '0200000f', mnemonic: 'ANDI.B #$000F, D0', length: 4, kind: 'normal' },
    { hex: '670a', mnemonic: 'BEQ.S $0000000C', length: 2, kind: 'cond_jump' },
    { hex: '23fc5345474100a14000', mnemonic: 'MOVE.L #$53454741, ($00A14000).L', length: 10, kind: 'normal' },
    { hex: '0839000600a1000d', mnemonic: 'BTST #6, ($00A1000D).L', length: 8, kind: 'normal' },
    { hex: '48e7fffe', mnemonic: 'MOVEM.L #$FFFE, -(A7)', length: 4, kind: 'normal' },
    { hex: '4a38f62a', mnemonic: 'TST.B ($F62A).W', length: 4, kind: 'normal' },
    { hex: '4e71', mnemonic: 'NOP', length: 2, kind: 'normal' },
    { hex: '4e75', mnemonic: 'RTS', length: 2, kind: 'ret' },
    { hex: '4e73', mnemonic: 'RTE', length: 2, kind: 'ret' },
    { hex: '4eb900000400', mnemonic: 'JSR ($00000400).L', length: 6, kind: 'call' },
    { hex: '4ed0', mnemonic: 'JMP (A0)', length: 2, kind: 'indirect_jump' },
    { hex: '7005', mnemonic: 'MOVEQ #5, D0', length: 2, kind: 'normal' },
  ];

  for (const v of vectors) {
    const insn = decodeM68kInstruction(Buffer.from(v.hex, 'hex'), 0);
    assert.equal(insn.mnemonic, v.mnemonic, `Expected ${v.mnemonic}, got ${insn.mnemonic}`);
    assert.equal(insn.length, v.length);
    assert.equal(insn.kind, v.kind);
  }
});

test('M68K CFG analyzer discovers blocks, indirect sites, and emits C++20 dispatch + fallback', () => {
  const rom = Buffer.alloc(4096, 0);
  rom.writeUInt32BE(0x00fffe00, 0x0000); // SSP
  rom.writeUInt32BE(0x00000200, 0x0004); // PC
  rom.writeUInt32BE(0x00000300, 0x0070); // HBlank
  rom.writeUInt32BE(0x00000310, 0x0078); // VBlank

  // 0x200: JSR ($00000220).L; JMP (A0)
  Buffer.from('4eb9000002204ed0', 'hex').copy(rom, 0x200);
  // 0x220: MOVEQ #1, D0; RTS
  Buffer.from('70014e75', 'hex').copy(rom, 0x220);
  // 0x300: RTE
  Buffer.from('4e73', 'hex').copy(rom, 0x300);
  // 0x310: NOP; RTE
  Buffer.from('4e714e73', 'hex').copy(rom, 0x310);

  const cfg = analyzeM68kCfg(rom);
  assert.equal(cfg.blockCount, 4);
  assert.equal(cfg.indirectSites.length, 1);
  assert.equal(cfg.indirectSites[0].mnemonic, 'JMP (A0)');

  const vec = extractM68kVectors(rom);
  const cpp = emitM68kRecompCpp('ps2', { title: 'Phantasy Star II', normalizedSha256: 'test' }, vec, cfg);
  assert.match(cpp, /inline bool dispatch\(M68kContext& ctx, MegaDriveBus& bus, uint32_t targetPc\)/);
  assert.match(cpp, /case 0x00000200u: block_0x00000200\(ctx, bus\); return true;/);
  assert.match(cpp, /case 0x00000310u: block_0x00000310\(ctx, bus\); return true;/);
  assert.match(cpp, /bus\.fallbackStepM68k\(ctx\)/);
});

test('M68K CFG analyzer parses real normalized PS2 and PS4 ROM boot and VBlank routines', (t) => {
  const ps2Path = 'build/rom_pipeline/normalized_roms/ps2_pt_br.bin';
  const ps4Path = 'build/rom_pipeline/normalized_roms/ps4_pt_br.bin';
  if (!fs.existsSync(ps2Path) || !fs.existsSync(ps4Path)) {
    t.skip('Normalized PS2/PS4 ROMs not present');
    return;
  }

  const ps2Cfg = analyzeM68kCfg(fs.readFileSync(ps2Path), { maxInstructions: 1500 });
  assert.ok(ps2Cfg.blockCount > 20, `Expected >20 CFG blocks in real PS2 ROM, got ${ps2Cfg.blockCount}`);
  const ps2Boot = ps2Cfg.blocks.find((b) => b.startPc === 0x0206);
  assert.ok(ps2Boot);
  assert.equal(ps2Boot.instructions[0].mnemonic, 'MOVE.B ($00A10001).L, D0');

  const ps4Cfg = analyzeM68kCfg(fs.readFileSync(ps4Path), { maxInstructions: 1500 });
  assert.ok(ps4Cfg.blockCount > 20, `Expected >20 CFG blocks in real PS4 ROM, got ${ps4Cfg.blockCount}`);
  assert.ok(ps4Cfg.ramVectorEntries.includes(0xffffecb0), 'PS4 RAM HBlank vector must be recorded for fallback');
  const ps4Boot = ps4Cfg.blocks.find((b) => b.startPc === 0x0220);
  assert.ok(ps4Boot);
  assert.equal(ps4Boot.instructions[0].mnemonic, 'TST.L ($00A10008).L');
});
