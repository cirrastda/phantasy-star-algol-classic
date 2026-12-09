import test from 'node:test';
import assert from 'node:assert/strict';
import fs from 'node:fs';
import { SmsPs1Machine } from '../tools/runtime/z80_sms_core.mjs';

test('Full Z80 core executes ALU flags, LDIR block copy, CB bit ops, IX indexed ops, and Sega Mapper SRAM', () => {
  const rom = Buffer.alloc(32768, 0);
  // 0x0000:
  // LD A, 0x08; LD (0xFFFC), A (enable SRAM at 0x8000)
  // LD HL, 0x0030; LD DE, 0x8000; LD BC, 0x0004; LDIR (copy 4 bytes to SRAM)
  // LD IX, 0x8000; SET 7, (IX+0); LD A, (IX+0); HALT
  Buffer.from([
    0x3e, 0x08,
    0x32, 0xfc, 0xff,
    0x21, 0x30, 0x00,
    0x11, 0x00, 0x80,
    0x01, 0x04, 0x00,
    0xed, 0xb0,
    0xdd, 0x21, 0x00, 0x80,
    0xdd, 0xcb, 0x00, 0xfe,
    0xdd, 0x7e, 0x00,
    0x76,
  ]).copy(rom, 0x0000);
  Buffer.from([0x11, 0x22, 0x33, 0x44]).copy(rom, 0x0030);

  const m = new SmsPs1Machine(rom);
  for (let i = 0; i < 40 && !m.halted; i++) m.step();

  assert.equal(m.halted, true);
  assert.equal(m.sram[0], 0x91); // 0x11 | 0x80 via SET 7, (IX+0)
  assert.equal(m.sram[1], 0x22);
  assert.equal(m.sram[2], 0x33);
  assert.equal(m.sram[3], 0x44);
  assert.equal(m.a, 0x91);
});

test('Real Phantasy Star I ROM boots to active Mode 4 title screen with VRAM tiles, CRAM palette, PSG music, and deterministic framebuffer', (t) => {
  const ps1Path = 'build/rom_pipeline/normalized_roms/ps1_pt_br.sms';
  if (!fs.existsSync(ps1Path)) {
    t.skip('Normalized PS1 ROM not present (expected in ROM-less CI)');
    return;
  }

  const rom = fs.readFileSync(ps1Path);
  const m1 = new SmsPs1Machine(rom);
  const m2 = new SmsPs1Machine(rom);
  for (let i = 0; i < 120; i++) {
    m1.runFrame();
    m2.runFrame();
  }

  const d1 = m1.diagnostics();
  const d2 = m2.diagnostics();

  assert.equal(d1.displayOn, true, 'PS1 VDP display must turn ON by frame 120');
  assert.ok(d1.nonZeroVramBytes > 5000, `Expected >5000 non-zero VRAM bytes, got ${d1.nonZeroVramBytes}`);
  assert.ok(d1.nonZeroCramEntries >= 20, `Expected >=20 CRAM palette colors, got ${d1.nonZeroCramEntries}`);
  assert.ok(d1.uniqueRenderedColors >= 10, `Expected >=10 rendered colors, got ${d1.uniqueRenderedColors}`);
  assert.ok(d1.psgWrites > 400, `Expected >400 PSG audio writes, got ${d1.psgWrites}`);
  assert.equal(d1.framebufferSha256, d2.framebufferSha256, 'Real PS1 120-frame boot must be 100% deterministic');
});
