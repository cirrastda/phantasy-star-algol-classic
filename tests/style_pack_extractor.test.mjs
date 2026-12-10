import test from 'node:test';
import assert from 'node:assert/strict';
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import { extractStylePacks } from '../tools/rom_pipeline/style_pack_extractor.mjs';

test('style_pack_extractor generates valid ALPK binary packs for ps1, ps2, ps4, ps1_remake, and ps2_remake', () => {
  const tmpOut = fs.mkdtempSync(path.join(os.tmpdir(), 'algol-style-packs-'));
  try {
    const manifest = extractStylePacks({
      normalizedDir: path.resolve('build/rom_pipeline/normalized_roms'),
      outDir: tmpOut
    });

    for (const id of ['ps1', 'ps2', 'ps4', 'ps1_remake', 'ps2_remake']) {
      assert.ok(manifest.packs[id], `missing pack ${id} in manifest`);
      const binPath = path.join(tmpOut, manifest.packs[id].packFile);
      assert.ok(fs.existsSync(binPath), `missing binary ${binPath}`);
      const bin = fs.readFileSync(binPath);
      assert.equal(bin.length, 528);
      assert.equal(bin.slice(0, 4).toString('ascii'), 'ALPK');
      assert.equal(bin.readUInt32LE(4), 1);
    }
  } finally {
    fs.rmSync(tmpOut, { recursive: true, force: true });
  }
});
