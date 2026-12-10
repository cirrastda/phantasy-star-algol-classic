import fs from 'node:fs';
import path from 'node:path';
import zlib from 'node:zlib';

// Standard Sega Mega Drive Nemesis decompressor (used by Phantasy Star II & IV)
export function decompressNemesis(buf, offset, maxOutTiles = 512) {
  if (offset + 4 >= buf.length) return null;
  const header = buf.readUInt16BE(offset);
  const xorMode = (header & 0x8000) !== 0;
  const numTiles = header & 0x7FFF;
  if (numTiles < 16 || numTiles > maxOutTiles) return null;

  let pos = offset + 2;
  const codes = new Map(); // (len << 8) | code -> { nybble, runLen }
  let curVal = 0;
  let tableEntries = 0;
  while (pos < buf.length && tableEntries < 256) {
    const b = buf[pos++];
    if (b === 0xFF) break;
    if ((b & 0x80) !== 0) {
      curVal = b & 0x0F;
      if (pos >= buf.length) return null;
      const b2 = buf[pos++];
      if (b2 === 0xFF) return null;
      const runLen = ((b2 >> 4) & 0x0F) + 1;
      const codeLen = b2 & 0x0F;
      if (codeLen === 0 || codeLen > 8 || pos >= buf.length) return null;
      const code = buf[pos++];
      codes.set((codeLen << 8) | code, { nybble: curVal, runLen });
      tableEntries++;
    } else {
      const runLen = ((b >> 4) & 0x0F) + 1;
      const codeLen = b & 0x0F;
      if (codeLen === 0 || codeLen > 8 || pos >= buf.length) return null;
      const code = buf[pos++];
      codes.set((codeLen << 8) | code, { nybble: curVal, runLen });
      tableEntries++;
    }
  }
  if (tableEntries < 4 || pos >= buf.length || buf[pos - 1] !== 0xFF) return null;

  let bitPos = pos * 8;
  const readBit = () => {
    const byteIdx = bitPos >> 3;
    if (byteIdx >= buf.length) return -1;
    const bit = (buf[byteIdx] >> (7 - (bitPos & 7))) & 1;
    bitPos++;
    return bit;
  };
  const readBits = (n) => {
    let v = 0;
    for (let i = 0; i < n; i++) {
      const b = readBit();
      if (b < 0) return -1;
      v = (v << 1) | b;
    }
    return v;
  };

  const out = Buffer.alloc(numTiles * 32);
  let outIdx = 0;
  let prevRow = 0;
  let curRow = 0;
  let nybCount = 0;
  let tileRow = 0;

  while (outIdx < out.length) {
    let code = 0;
    let entry = null;
    for (let len = 1; len <= 8; len++) {
      const b = readBit();
      if (b < 0) return null;
      code = (code << 1) | b;
      if (len === 6 && code === 0x3F) {
        // Inline raw 4-bit run + 4-bit nybble
        const r = readBits(4);
        const nyb = readBits(4);
        if (r < 0 || nyb < 0) return null;
        entry = { nybble: nyb, runLen: (r & 0x0F) + 1 };
        break;
      }
      const hit = codes.get((len << 8) | code);
      if (hit) { entry = hit; break; }
    }
    if (!entry) return null;

    for (let k = 0; k < entry.runLen && outIdx < out.length; k++) {
      curRow = ((curRow << 4) | entry.nybble) >>> 0;
      nybCount++;
      if (nybCount === 8) {
        const finalRow = xorMode ? ((curRow ^ prevRow) >>> 0) : curRow;
        prevRow = finalRow;
        out.writeUInt32BE(finalRow, outIdx);
        outIdx += 4;
        nybCount = 0;
        curRow = 0;
        tileRow++;
        if (tileRow === 8) {
          tileRow = 0;
        }
      }
    }
  }
  return { numTiles, xorMode, tiles: out, compressedBytes: (bitPos >> 3) - offset };
}

function encodePngRgba(width, height, rgba) {
  const raw = Buffer.alloc(height * (1 + width * 4));
  for (let y = 0; y < height; y++) {
    raw[y * (1 + width * 4)] = 0;
    rgba.copy(raw, y * (1 + width * 4) + 1, y * width * 4, (y + 1) * width * 4);
  }
  const crcTable = new Uint32Array(256);
  for (let n = 0; n < 256; n++) {
    let c = n;
    for (let k = 0; k < 8; k++) c = (c & 1) ? (0xEDB88320 ^ (c >>> 1)) : (c >>> 1);
    crcTable[n] = c >>> 0;
  }
  const crc32 = (b) => {
    let c = 0xFFFFFFFF;
    for (let i = 0; i < b.length; i++) c = crcTable[(c ^ b[i]) & 0xFF] ^ (c >>> 8);
    return (c ^ 0xFFFFFFFF) >>> 0;
  };
  const chunk = (type, data) => {
    const len = Buffer.alloc(4);
    len.writeUInt32BE(data.length, 0);
    const td = Buffer.concat([Buffer.from(type, 'ascii'), data]);
    const crc = Buffer.alloc(4);
    crc.writeUInt32BE(crc32(td), 0);
    return Buffer.concat([len, td, crc]);
  };
  const ihdr = Buffer.alloc(13);
  ihdr.writeUInt32BE(width, 0);
  ihdr.writeUInt32BE(height, 4);
  ihdr[8] = 8; ihdr[9] = 6; ihdr[10] = 0; ihdr[11] = 0; ihdr[12] = 0;
  return Buffer.concat([
    Buffer.from([137, 80, 78, 71, 13, 10, 26, 10]),
    chunk('IHDR', ihdr),
    chunk('IDAT', zlib.deflateSync(raw)),
    chunk('IEND', Buffer.alloc(0))
  ]);
}

function renderTilesetSheet(tilesBuf, numTiles, palette, cols = 16) {
  const rows = Math.ceil(numTiles / cols);
  const w = cols * 8;
  const h = rows * 8;
  const rgba = Buffer.alloc(w * h * 4);
  for (let t = 0; t < numTiles; t++) {
    const tx = (t % cols) * 8;
    const ty = Math.floor(t / cols) * 8;
    const base = t * 32;
    for (let y = 0; y < 8; y++) {
      for (let x = 0; x < 8; x += 2) {
        const b = tilesBuf[base + y * 4 + (x >> 1)];
        const c0 = palette[(b >> 4) & 0x0F] || [0, 0, 0];
        const c1 = palette[b & 0x0F] || [0, 0, 0];
        const i0 = ((ty + y) * w + (tx + x)) * 4;
        rgba[i0] = c0[0]; rgba[i0 + 1] = c0[1]; rgba[i0 + 2] = c0[2]; rgba[i0 + 3] = 255;
        rgba[i0 + 4] = c1[0]; rgba[i0 + 5] = c1[1]; rgba[i0 + 6] = c1[2]; rgba[i0 + 7] = 255;
      }
    }
  }
  return encodePngRgba(w, h, rgba);
}

// CLI execution when run directly
if (process.argv[1] && process.argv[1].endsWith('md_tile_extractor.mjs')) {
  const outDir = path.resolve('build/style_packs/rom_sheets');
  fs.mkdirSync(outDir, { recursive: true });
  const grayPal = Array.from({ length: 16 }, (_, i) => [i * 17, i * 17, i * 17]);

  for (const [name, romRel] of [['ps2', 'build/rom_pipeline/normalized_roms/ps2_pt_br.bin'], ['ps4', 'build/rom_pipeline/normalized_roms/ps4_pt_br.bin']]) {
    const romPath = path.resolve(romRel);
    if (!fs.existsSync(romPath)) continue;
    const rom = fs.readFileSync(romPath);
    const hits = [];
    for (let off = 0; off < rom.length - 64; off += 2) {
      const hdr = rom.readUInt16BE(off);
      const nt = hdr & 0x7FFF;
      if (nt >= 64 && nt <= 400) {
        const res = decompressNemesis(rom, off, 400);
        if (res && res.compressedBytes > 256) {
          hits.push({ off, ...res });
          off += Math.max(2, (res.compressedBytes & ~1) - 2);
        }
      }
    }
    hits.sort((a, b) => b.numTiles - a.numTiles);
    console.log(`[MD-Extract] ${name}: found ${hits.length} Nemesis blocks (top=${hits.slice(0, 5).map(h => `@0x${h.off.toString(16)}:${h.numTiles}t`).join(', ')})`);
    for (let i = 0; i < Math.min(4, hits.length); i++) {
      const png = renderTilesetSheet(hits[i].tiles, hits[i].numTiles, grayPal, 16);
      fs.writeFileSync(path.join(outDir, `${name}_block${i}_0x${hits[i].off.toString(16)}.png`), png);
    }
  }
}
