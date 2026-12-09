import test from 'node:test';
import assert from 'node:assert/strict';
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import { stageWindowsPackage } from '../tools/packaging/package_windows.mjs';

test('Windows packager stages a 100% ROM-free distribution bundle with transitions, locales, shaders, and SHA-256 manifest', () => {
  const tmpOut = fs.mkdtempSync(path.join(os.tmpdir(), 'algol-pkg-test-'));
  try {
    const { manifest, manifestPath, outDir } = stageWindowsPackage({
      rootDir: process.cwd(),
      outDir: path.join(tmpOut, 'PhantasyStarAlgolClassic-win64'),
    });

    assert.equal(manifest.romFreeVerified, true);
    assert.ok(fs.existsSync(manifestPath));
    assert.ok(fs.existsSync(path.join(outDir, 'roms', 'PLACE_ROMS_HERE.txt')));
    assert.ok(manifest.fileCount >= 18, `Expected >=18 packaged asset files, got ${manifest.fileCount}`);

    // Verify transitions, locales, shaders, config are included and ZERO ROM files exist
    const paths = manifest.files.map((f) => f.path);
    assert.ok(paths.includes('config/default_settings.json'));
    assert.ok(paths.includes('transitions/01_ps1_to_ps2.json'));
    assert.ok(paths.includes('shaders/classic_sea_of_stars.frag'));
    assert.ok(paths.includes('locales/rom_overlays/ps4/pt-BR.json'));

    for (const p of paths) {
      assert.doesNotMatch(p, /\.(sms|smd|bin|gen|gsv|srm)$/i, `ROM/save file must NEVER be packaged: ${p}`);
    }
  } finally {
    fs.rmSync(tmpOut, { recursive: true, force: true });
  }
});
