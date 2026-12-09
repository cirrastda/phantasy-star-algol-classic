import test from 'node:test';
import assert from 'node:assert/strict';
import {
  extractZ80Vectors,
  extractM68kVectors,
  generateCppRecompStub,
} from '../tools/recomp/vector_extractor.mjs';

test('Z80 vector extractor reads reset, IRQ, NMI and bank count', () => {
  const sms = Buffer.alloc(524288, 0);
  sms[0x0000] = 0xf3; // DI
  sms[0x0001] = 0xed; // IM 1
  sms[0x0002] = 0x56;
  sms[0x0038] = 0xc3; // JP
  sms[0x0066] = 0xed; // RETN

  const vec = extractZ80Vectors(sms);
  assert.equal(vec.architecture, 'z80');
  assert.equal(vec.bankCount16KiB, 32);
  assert.deepEqual(vec.vectors.reset.opcodePreview.slice(0, 3), ['0xf3', '0xed', '0x56']);

  const cpp = generateCppRecompStub('ps1', { normalizedSha256: 'deadbeef' }, vec);
  assert.match(cpp, /namespace algol::recomp::ps1/);
  assert.match(cpp, /kBankCount16KiB = 32u/);
  assert.match(cpp, /Z80Context& ctx/);
});

test('M68K vector extractor reads big-endian SSP, PC, HBlank and VBlank vectors', () => {
  const md = Buffer.alloc(1048576, 0);
  md.writeUInt32BE(0x00fffe00, 0x0000);
  md.writeUInt32BE(0x00000200, 0x0004);
  md.writeUInt32BE(0x00000410, 0x0070);
  md.writeUInt32BE(0x00000520, 0x0078);

  const vec = extractM68kVectors(md);
  assert.equal(vec.architecture, 'm68k');
  assert.equal(vec.endianness, 'big');
  assert.equal(vec.vectors.initialSsp, '0x00FFFE00');
  assert.equal(vec.vectors.initialPc, '0x00000200');
  assert.equal(vec.vectors.hblankIrqLevel4, '0x00000410');
  assert.equal(vec.vectors.vblankIrqLevel6, '0x00000520');

  const cpp = generateCppRecompStub('ps2', { normalizedSha256: 'cafebabe' }, vec);
  assert.match(cpp, /namespace algol::recomp::ps2/);
  assert.match(cpp, /kInitialSSP = 0x00FFFE00u/);
  assert.match(cpp, /kInitialPC  = 0x00000200u/);
  assert.match(cpp, /M68kContext& ctx/);
});
