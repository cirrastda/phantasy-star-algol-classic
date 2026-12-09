import test from 'node:test';
import assert from 'node:assert/strict';
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import { createLauncherServer } from '../tools/launcher/server.mjs';

function makeSyntheticSmsRom() {
  const buf = Buffer.alloc(524288, 0);
  buf[0x0000] = 0xf3; // DI
  buf[0x0001] = 0xed; // IM 1
  buf[0x0002] = 0x56;
  buf[0x0003] = 0x76; // HALT
  buf.write('TMR SEGA', 0x7ff0, 'latin1');
  buf[0x7fff] = 0x40;
  return buf;
}

test('Builder HTTP API serves UI, validates ROM uploads, persists GPU/language build config, and runs rebuild pipeline', async () => {
  const tmpDir = fs.mkdtempSync(path.join(os.tmpdir(), 'algol-builder-test-'));
  const server = createLauncherServer({
    rootDir: process.cwd(),
    romsDir: path.join(tmpDir, 'roms'),
    romOutDir: path.join(tmpDir, 'rom_pipeline'),
    recompOutDir: path.join(tmpDir, 'generated_recomp'),
    buildConfigPath: path.join(tmpDir, 'build_config.json'),
  });

  await new Promise((resolve) => server.listen(0, '127.0.0.1', resolve));
  const { port } = server.address();
  const baseUrl = `http://127.0.0.1:${port}`;

  try {
    const htmlRes = await fetch(`${baseUrl}/`);
    assert.equal(htmlRes.status, 200);
    const html = await htmlRes.text();
    assert.match(html, /Phantasy Star Algol Classic/);

    // Persist build config (language + graphics backend)
    const cfgRes = await fetch(`${baseUrl}/api/build-config`, {
      method: 'POST',
      headers: { 'Content-Type': 'application/json' },
      body: JSON.stringify({ language: 'en-US', graphicsBackend: 'vulkan' }),
    });
    assert.equal(cfgRes.status, 200);
    const savedCfg = await (await fetch(`${baseUrl}/api/build-config`)).json();
    assert.equal(savedCfg.language, 'en-US');
    assert.equal(savedCfg.graphicsBackend, 'vulkan');

    // Rejects invalid ROM upload
    const badRes = await fetch(`${baseUrl}/api/roms/upload`, {
      method: 'POST',
      headers: { 'x-rom-filename': 'not_a_rom.bin' },
      body: Buffer.from('hello world'),
    });
    assert.equal(badRes.status, 400);

    // Accepts valid synthetic PS1 SMS ROM upload
    const okUpload = await fetch(`${baseUrl}/api/roms/upload`, {
      method: 'POST',
      headers: { 'x-rom-filename': 'Phantasy_Star_(Brazil).sms' },
      body: makeSyntheticSmsRom(),
    });
    assert.equal(okUpload.status, 200);
    const uploadJson = await okUpload.json();
    assert.equal(uploadJson.ok, true);
    assert.equal(uploadJson.inspection.gameId, 'ps1');

    // Triggers full rebuild pipeline
    const rebuildRes = await fetch(`${baseUrl}/api/rebuild`, { method: 'POST' });
    assert.equal(rebuildRes.status, 200);
    const rebuildJson = await rebuildRes.json();
    assert.equal(rebuildJson.ok, true);
    const ps1Slot = rebuildJson.status.slots.find((s) => s.gameId === 'ps1');
    assert.equal(ps1Slot.ready, true);
    assert.ok(ps1Slot.recomp.blockCount >= 1);
  } finally {
    await new Promise((resolve) => server.close(resolve));
    fs.rmSync(tmpDir, { recursive: true, force: true });
  }
});
