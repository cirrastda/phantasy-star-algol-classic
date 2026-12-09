import test from 'node:test';
import assert from 'node:assert/strict';
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import {
  SMD_BLOCK_SIZE,
  SMD_HEADER_SIZE,
  isSmdInterleaved,
  deinterleaveSmd,
  interleaveToSmd,
} from '../tools/rom_pipeline/smd_deinterleave.mjs';
import { inspectRomBuffer } from '../tools/rom_pipeline/rom_inspector.mjs';
import { ingestRomsDirectory } from '../tools/rom_pipeline/cli.mjs';

function makeSyntheticSmsRom({ regionNibble = 4 } = {}) {
  const buf = Buffer.alloc(524288, 0);
  buf.write('TMR SEGA', 0x7ff0, 'latin1');
  buf.writeUInt16LE(0x1234, 0x7ffa);
  buf[0x7ffc] = 0x00;
  buf[0x7ffd] = 0x95;
  buf[0x7ffe] = 0x00;
  buf[0x7fff] = (regionNibble << 4) | 0x00;
  return buf;
}

function makeSyntheticMdRom({ title, productCode, size = 1048576 }) {
  const buf = Buffer.alloc(size, 0);
  buf.writeUInt32BE(0x00ffff00, 0x0000); // Initial SSP
  buf.writeUInt32BE(0x00000200, 0x0004); // Initial PC
  buf.write('SEGA MEGA DRIVE ', 0x100, 'latin1');
  buf.write('(C)SEGA 1989.JUN', 0x110, 'latin1');
  buf.write(title.padEnd(48, ' '), 0x120, 'latin1');
  buf.write(title.padEnd(48, ' '), 0x150, 'latin1');
  buf.write(productCode.padEnd(14, ' '), 0x180, 'latin1');
  buf.writeUInt16BE(0xabcd, 0x18e);
  buf.writeUInt32BE(0x00000000, 0x1a0);
  buf.writeUInt32BE(size - 1, 0x1a4);
  buf.write('JUE             ', 0x1f0, 'latin1');
  return buf;
}

test('SMD deinterleave round-trip restores exact raw Mega Drive bytes', () => {
  const raw = makeSyntheticMdRom({
    title: 'PHANTASY STAR 2',
    productCode: 'GM 00005501-01',
    size: SMD_BLOCK_SIZE * 4,
  });
  const smd = interleaveToSmd(raw);
  assert.equal(smd.length, SMD_HEADER_SIZE + raw.length);
  assert.equal(isSmdInterleaved(smd), true);

  const restored = deinterleaveSmd(smd);
  assert.equal(Buffer.compare(restored, raw), 0);
});

test('ROM inspector identifies synthetic PS1 (SMS), PS2 (SMD), PS4 (BIN) and ignores .gsv sidecars', () => {
  const sms = inspectRomBuffer(makeSyntheticSmsRom({ regionNibble: 3 }), 'Phantasy_Star_(Japan).sms');
  assert.equal(sms.kind, 'rom');
  assert.equal(sms.gameId, 'ps1');
  assert.equal(sms.cpu, 'z80');
  assert.equal(sms.supportsFmYm2413, true);
  assert.equal(sms.bankCount16KiB, 32);

  const ps2Smd = interleaveToSmd(
    makeSyntheticMdRom({ title: 'PHANTASY STAR 2', productCode: 'GM 00005501-01', size: SMD_BLOCK_SIZE * 2 })
  );
  const ps2 = inspectRomBuffer(ps2Smd, 'PS2PORT.SMD');
  assert.equal(ps2.kind, 'rom');
  assert.equal(ps2.gameId, 'ps2');
  assert.equal(ps2.cpu, 'm68k');
  assert.equal(ps2.sourceFormat, 'smd');
  assert.equal(ps2.deinterleaved, true);
  assert.equal(ps2.languageHint, 'pt-BR');

  const ps4Bin = makeSyntheticMdRom({
    title: 'PHANTASY STAR The end of the millennium',
    productCode: 'GM MK-1307 -00',
    size: SMD_BLOCK_SIZE * 4,
  });
  const ps4 = inspectRomBuffer(ps4Bin, 'Phantasy_Star_IV_(BR).bin');
  assert.equal(ps4.kind, 'rom');
  assert.equal(ps4.gameId, 'ps4');
  assert.equal(ps4.deinterleaved, false);

  const gsv = inspectRomBuffer(Buffer.alloc(16383), 'PS2PORT.GSV');
  assert.equal(gsv.kind, 'ignored_sidecar');
});

test('Real local ROMs in roms/ ingest cleanly into a complete trilogy manifest', (t) => {
  const romsDir = path.resolve('roms');
  if (!fs.existsSync(romsDir) || fs.readdirSync(romsDir).length === 0) {
    t.skip('No local ROMs in roms/ (expected in ROM-less CI environments)');
    return;
  }

  const tmpOut = fs.mkdtempSync(path.join(os.tmpdir(), 'algol-rom-test-'));
  try {
    const { manifest } = ingestRomsDirectory(romsDir, tmpOut);
    assert.equal(manifest.trilogyReady, true, 'All 3 trilogy ROMs (PS1, PS2, PS4) must be detected');
    assert.equal(manifest.primary.ps1.platform, 'sms');
    assert.equal(manifest.primary.ps2.platform, 'megadrive');
    assert.equal(manifest.primary.ps2.deinterleaved, true);
    assert.equal(manifest.primary.ps2.normalizedSize, 1048576);
    assert.equal(manifest.primary.ps4.platform, 'megadrive');
    assert.equal(manifest.primary.ps4.normalizedSize, 3145728);
    assert.equal(manifest.unrecognized.length, 0);
  } finally {
    fs.rmSync(tmpOut, { recursive: true, force: true });
  }
});
