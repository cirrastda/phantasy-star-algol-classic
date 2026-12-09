import test from 'node:test';
import assert from 'node:assert/strict';
import fs from 'node:fs';
import {
  HeadlessSmsRuntime,
  HeadlessMegaDriveRuntime,
  runHeadlessTrilogyBoot,
} from '../tools/runtime/headless_runner.mjs';

test('Headless SMS runtime executes deterministic boot frames, VDP/PSG I/O, and seals Save State', () => {
  const rom = Buffer.alloc(32768, 0);
  // DI; IM 1; LD SP, 0xCB00; LD A, 0x9F; OUT (0x7F), A; LD A, 0x00; OUT (0xBF), A; LD A, 0x87; OUT (0xBF), A; EI; loop: HALT; JR loop
  Buffer.from([
    0xf3, 0xed, 0x56,
    0x31, 0x00, 0xcb,
    0x3e, 0x9f, 0xd3, 0x7f,
    0x3e, 0x00, 0xd3, 0xbf,
    0x3e, 0x87, 0xd3, 0xbf,
    0xfb, 0x76, 0x18, 0xfd,
  ]).copy(rom, 0x0000);
  // 0x0038 IRQ: IN A, (0xBF); RET
  Buffer.from([0xdb, 0xbf, 0xc9]).copy(rom, 0x0038);

  const rt1 = new HeadlessSmsRuntime(rom);
  const snap1 = rt1.runFrames(5, 32);
  const rt2 = new HeadlessSmsRuntime(rom);
  const snap2 = rt2.runFrames(5, 32);

  assert.equal(snap1.framesExecuted, 5);
  assert.equal(snap1.psgWrites, 1);
  assert.equal(snap1.vdpControlWrites, 2);
  assert.equal(snap1.frameHash, snap2.frameHash, 'Headless boot must be 100% deterministic');

  const save = rt1.saveState();
  assert.equal(save.magic, 'ALGL');
  assert.equal(save.gameId, 'ps1');
  assert.equal(save.frameNumber, 5);
});

test('Headless Mega Drive runtime unlocks TMSS SEGA register and produces deterministic frame hash', () => {
  const rom = Buffer.alloc(4096, 0);
  rom.writeUInt32BE(0x00fffe00, 0x0000);
  rom.writeUInt32BE(0x00000200, 0x0004);
  rom.writeUInt32BE(0x00000300, 0x0078);
  // 0x200: MOVE.L #'SEGA', ($00A14000).L; NOP; BRA.S -2
  Buffer.from('23fc5345474100a140004e7160fe', 'hex').copy(rom, 0x0200);

  const rt = new HeadlessMegaDriveRuntime(rom, 'ps2');
  const snap = rt.runFrames(4, 16);
  assert.equal(snap.framesExecuted, 4);
  assert.equal(snap.tmssUnlocked, true);
  assert.equal(snap.resolution, '320x224');

  const save = rt.saveState();
  assert.equal(save.magic, 'ALGL');
  assert.equal(save.gameId, 'ps2');
});

test('Real normalized PS1, PS2, and PS4 ROMs complete deterministic N-frame headless boot', (t) => {
  const manifestPath = 'build/rom_pipeline/rom_manifest.json';
  if (!fs.existsSync(manifestPath)) {
    t.skip('ROM manifest not present (expected in ROM-less CI)');
    return;
  }

  const run1 = runHeadlessTrilogyBoot(manifestPath, 10);
  const run2 = runHeadlessTrilogyBoot(manifestPath, 10);

  for (const id of ['ps1', 'ps2', 'ps4']) {
    assert.ok(run1[id], `Expected headless boot result for ${id}`);
    assert.equal(run1[id].boot.framesExecuted, 10);
    assert.ok(run1[id].boot.instructionsExecuted > 100);
    assert.equal(run1[id].boot.frameHash, run2[id].boot.frameHash, `${id} headless boot must be deterministic`);
    assert.equal(run1[id].saveState.magic, 'ALGL');
  }

  // Real PS2 and PS4 boot sequences must reach TMSS 'SEGA' unlock
  assert.equal(run1.ps2.boot.tmssUnlocked, true, 'Real PS2 ROM should execute TMSS unlock during boot');
  assert.equal(run1.ps4.boot.tmssUnlocked, true, 'Real PS4 ROM should execute TMSS unlock during boot');
});
