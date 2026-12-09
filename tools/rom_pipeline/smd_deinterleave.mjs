/**
 * Super Magic Drive (.smd) deinterleaving utility for Mega Drive / Genesis ROMs.
 * SMD format: 512-byte header followed by N 16 KiB (16384-byte) interleaved blocks.
 * Within each 16 KiB block:
 *   - First 8192 bytes contain the ODD bytes (indices 1, 3, 5, ...)
 *   - Last  8192 bytes contain the EVEN bytes (indices 0, 2, 4, ...)
 */

export const SMD_HEADER_SIZE = 512;
export const SMD_BLOCK_SIZE = 16384;
export const SMD_HALF_BLOCK = 8192;

export function isSmdInterleaved(buffer) {
  if (!Buffer.isBuffer(buffer)) {
    throw new TypeError('Expected a Buffer');
  }
  if (buffer.length < SMD_HEADER_SIZE + SMD_BLOCK_SIZE) {
    return false;
  }
  if ((buffer.length - SMD_HEADER_SIZE) % SMD_BLOCK_SIZE !== 0) {
    return false;
  }
  // Standard SMD magic bytes at offset 0x08..0x09 are 0xAA 0xBB
  const hasMagic = buffer[8] === 0xaa && buffer[9] === 0xbb;
  if (hasMagic) {
    return true;
  }
  // Fallback: test deinterleaving the first block to see if SEGA header appears at 0x100
  const firstBlock = deinterleaveBlock(buffer.subarray(SMD_HEADER_SIZE, SMD_HEADER_SIZE + SMD_BLOCK_SIZE));
  const sig = firstBlock.subarray(0x100, 0x104).toString('latin1');
  return sig === 'SEGA';
}

export function deinterleaveBlock(block) {
  if (block.length !== SMD_BLOCK_SIZE) {
    throw new RangeError(`Expected ${SMD_BLOCK_SIZE}-byte SMD block, got ${block.length}`);
  }
  const out = Buffer.allocUnsafe(SMD_BLOCK_SIZE);
  for (let i = 0; i < SMD_HALF_BLOCK; i++) {
    out[2 * i + 1] = block[i];
    out[2 * i] = block[SMD_HALF_BLOCK + i];
  }
  return out;
}

export function deinterleaveSmd(buffer) {
  if (!isSmdInterleaved(buffer)) {
    throw new Error('Buffer is not a valid Super Magic Drive (.smd) interleaved ROM');
  }
  const payloadSize = buffer.length - SMD_HEADER_SIZE;
  const blockCount = payloadSize / SMD_BLOCK_SIZE;
  const result = Buffer.allocUnsafe(payloadSize);

  for (let b = 0; b < blockCount; b++) {
    const srcOffset = SMD_HEADER_SIZE + b * SMD_BLOCK_SIZE;
    const dstOffset = b * SMD_BLOCK_SIZE;
    const block = buffer.subarray(srcOffset, srcOffset + SMD_BLOCK_SIZE);
    for (let i = 0; i < SMD_HALF_BLOCK; i++) {
      result[dstOffset + 2 * i + 1] = block[i];
      result[dstOffset + 2 * i] = block[SMD_HALF_BLOCK + i];
    }
  }
  return result;
}

/**
 * Helper used in automated tests to construct valid SMD-interleaved fixtures from raw MD buffers.
 */
export function interleaveToSmd(rawBuffer) {
  if (!Buffer.isBuffer(rawBuffer) || rawBuffer.length === 0 || rawBuffer.length % SMD_BLOCK_SIZE !== 0) {
    throw new RangeError(`Raw MD buffer length must be a positive multiple of ${SMD_BLOCK_SIZE}`);
  }
  const blockCount = rawBuffer.length / SMD_BLOCK_SIZE;
  const header = Buffer.alloc(SMD_HEADER_SIZE, 0);
  header[0] = blockCount & 0xff;
  header[1] = 0x03;
  header[8] = 0xaa;
  header[9] = 0xbb;
  header[10] = 0x06;

  const out = Buffer.allocUnsafe(SMD_HEADER_SIZE + rawBuffer.length);
  header.copy(out, 0);

  for (let b = 0; b < blockCount; b++) {
    const srcOffset = b * SMD_BLOCK_SIZE;
    const dstOffset = SMD_HEADER_SIZE + b * SMD_BLOCK_SIZE;
    for (let i = 0; i < SMD_HALF_BLOCK; i++) {
      out[dstOffset + i] = rawBuffer[srcOffset + 2 * i + 1];
      out[dstOffset + SMD_HALF_BLOCK + i] = rawBuffer[srcOffset + 2 * i];
    }
  }
  return out;
}
