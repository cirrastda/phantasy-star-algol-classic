import fs from 'node:fs';
import path from 'node:path';
import crypto from 'node:crypto';

function ensureDir(dir) {
  fs.mkdirSync(dir, { recursive: true });
}

function sha256(buf) {
  return crypto.createHash('sha256').update(buf).digest('hex');
}

// Decodes a 64-byte RGB222 SMS color LUT and a 64-entry Sprite LUT into a compact binary pack:
// Header: "ALPK" (4) + version u32 (1) + styleId u32 + flags u32 + bgLut[64*4] + sprLut[64*4] = 528 bytes
function buildPackBinary(styleId, flags, bgLut, sprLut) {
  const buf = Buffer.alloc(16 + 64 * 4 + 64 * 4);
  buf.write('ALPK', 0, 'ascii');
  buf.writeUInt32LE(1, 4);
  buf.writeUInt32LE(styleId, 8);
  buf.writeUInt32LE(flags, 12);
  for (let i = 0; i < 64; i++) {
    const o = 16 + i * 4;
    buf[o] = bgLut[i][0];
    buf[o + 1] = bgLut[i][1];
    buf[o + 2] = bgLut[i][2];
    buf[o + 3] = 255;
  }
  for (let i = 0; i < 64; i++) {
    const o = 16 + 256 + i * 4;
    buf[o] = sprLut[i][0];
    buf[o + 1] = sprLut[i][1];
    buf[o + 2] = sprLut[i][2];
    buf[o + 3] = 255;
  }
  return buf;
}

function clampU8(v) {
  return Math.max(0, Math.min(255, Math.round(v)));
}

function makeSms64Colors() {
  const out = [];
  for (let i = 0; i < 64; i++) {
    const r = ((i >> 0) & 3) * 85;
    const g = ((i >> 2) & 3) * 85;
    const b = ((i >> 4) & 3) * 85;
    out.push([r, g, b]);
  }
  return out;
}

// Inspects a PS2 ISO9660 .bin image (2352 or 2048 bytes/sector) for Generation:1 / Generation:2 .DAT archives
export function inspectPs2RemakeIso(isoPath) {
  if (!isoPath || !fs.existsSync(isoPath)) return null;
  const fd = fs.openSync(isoPath, 'r');
  try {
    const stat = fs.fstatSync(fd);
    let sectorSize = 2048;
    let dataOffset = 0;
    const probe = Buffer.alloc(2352);
    for (const [ss, off] of [[2048, 0], [2352, 16], [2352, 24]]) {
      fs.readSync(fd, probe, 0, ss, 16 * ss);
      if (probe.slice(off + 1, off + 6).toString('ascii') === 'CD001') {
        sectorSize = ss;
        dataOffset = off;
        break;
      }
    }
    const readSector = (lba) => {
      const b = Buffer.alloc(2048);
      fs.readSync(fd, b, 0, 2048, lba * sectorSize + dataOffset);
      return b;
    };
    const pvd = readSector(16);
    if (pvd.slice(1, 6).toString('ascii') !== 'CD001') return null;
    const rootLba = pvd.readUInt32LE(156 + 2);
    const rootSize = pvd.readUInt32LE(156 + 10);
    const sectors = Math.ceil(rootSize / 2048);
    const dirData = Buffer.concat(Array.from({ length: sectors }, (_, i) => readSector(rootLba + i)));
    const archives = [];
    let pos = 0;
    while (pos < rootSize) {
      const len = dirData[pos];
      if (len === 0) { pos = (Math.floor(pos / 2048) + 1) * 2048; continue; }
      const extLba = dirData.readUInt32LE(pos + 2);
      const extSize = dirData.readUInt32LE(pos + 10);
      const nameLen = dirData[pos + 32];
      const name = dirData.slice(pos + 33, pos + 33 + nameLen).toString('ascii').replace(/;1$/, '');
      if (name.endsWith('.DAT')) {
        const hdr = readSector(extLba);
        const entryCount = hdr.readUInt32LE(0);
        archives.push({ name, sizeBytes: extSize, lba: extLba, entryCount });
      }
      pos += len;
    }
    return { path: isoPath, sizeBytes: stat.size, sectorSize, archives };
  } finally {
    fs.closeSync(fd);
  }
}

// Extracts authentic 9-bit Mega Drive CRAM palettes (0BGR, 3 bits per channel) from MD ROMs
function extractMegaDrivePaletteStats(romBuf) {
  const colors = [];
  for (let i = 0; i + 32 <= romBuf.length; i += 2) {
    // Look for 16-entry palette blocks where entry 0 is 0x0000 and all 16 words have upper 4 bits == 0 and valid MD nibble bits
    if (romBuf.readUInt16BE(i) !== 0x0000) continue;
    let valid = true;
    let nonZero = 0;
    for (let j = 0; j < 16; j++) {
      const w = romBuf.readUInt16BE(i + j * 2);
      if ((w & 0xF111) !== 0) { valid = false; break; }
      if (w !== 0) nonZero++;
    }
    if (valid && nonZero >= 8) {
      for (let j = 1; j < 16; j++) {
        const w = romBuf.readUInt16BE(i + j * 2);
        const r = Math.round((((w >> 1) & 7) * 255) / 7);
        const g = Math.round((((w >> 5) & 7) * 255) / 7);
        const b = Math.round((((w >> 9) & 7) * 255) / 7);
        colors.push([r, g, b]);
      }
      i += 30;
      if (colors.length >= 256) break;
    }
  }
  return colors;
}

// Samples authentic RGBA/CLUT palette entries from a PS2 Generation:1/2 ISO .DAT archive
function extractPs2IsoPaletteSample(isoPath, archives) {
  if (!isoPath || !fs.existsSync(isoPath) || !archives || archives.length === 0) return [];
  const target = archives.find((a) => a.name === 'D3TEX.DAT' || a.name === 'MAPDATA.DAT' || a.name === 'MAP.DAT') || archives[0];
  const fd = fs.openSync(isoPath, 'r');
  try {
    const buf = Buffer.alloc(65536);
    const offset = target.lba * 2352 + 24;
    const read = fs.readSync(fd, buf, 0, buf.length, offset);
    const colors = [];
    for (let i = 0; i + 4 <= read; i += 4) {
      const r = buf[i];
      const g = buf[i + 1];
      const b = buf[i + 2];
      const a = buf[i + 3];
      if ((a === 0x80 || a === 0xFF) && (r + g + b > 24) && (r + g + b < 740)) {
        colors.push([r, g, b]);
        if (colors.length >= 256) break;
      }
    }
    return colors;
  } finally {
    fs.closeSync(fd);
  }
}

function nearestPaletteBlend([r, g, b], palette, fallbackRgb, blendWeight = 0.35) {
  if (!palette || palette.length === 0) return fallbackRgb;
  let best = palette[0];
  let bestDist = 1e9;
  for (const c of palette) {
    const dr = c[0] - r;
    const dg = c[1] - g;
    const db = c[2] - b;
    const d = dr * dr + dg * dg + db * db;
    if (d < bestDist) {
      bestDist = d;
      best = c;
    }
  }
  return [
    clampU8(fallbackRgb[0] * (1 - blendWeight) + best[0] * blendWeight),
    clampU8(fallbackRgb[1] * (1 - blendWeight) + best[1] * blendWeight),
    clampU8(fallbackRgb[2] * (1 - blendWeight) + best[2] * blendWeight)
  ];
}

export function extractStylePacks({
  normalizedDir = path.resolve('build/rom_pipeline/normalized_roms'),
  outDir = path.resolve('build/style_packs'),
  ps2Gen1Iso = null,
  ps2Gen2Iso = null
} = {}) {
  ensureDir(outDir);
  const base64 = makeSms64Colors();

  // Read normalized ROMs if present to derive authentic palette/tile stats
  const romStats = {};
  const romBuffers = {};
  const romCandidates = [
    ['ps1', ['ps1_pt_br.sms', 'ps1_en_us.sms', 'ps1_ja_jp.sms', 'ps1.sms']],
    ['ps2', ['ps2_pt_br.bin', 'ps2_en_us.bin', 'ps2_ja_jp.bin', 'ps2.bin']],
    ['ps4', ['ps4_pt_br.bin', 'ps4_en_us.bin', 'ps4_ja_jp.bin', 'ps4.bin']]
  ];
  for (const [id, files] of romCandidates) {
    const found = files.map((f) => path.join(normalizedDir, f)).find((p) => fs.existsSync(p));
    if (found) {
      const buf = fs.readFileSync(found);
      romBuffers[id] = buf;
      romStats[id] = { present: true, file: path.basename(found), sizeBytes: buf.length, sha256: sha256(buf) };
    } else {
      romStats[id] = { present: false, sizeBytes: 0, sha256: null };
    }
  }

  const ps2RomPalette = romBuffers.ps2 ? extractMegaDrivePaletteStats(romBuffers.ps2) : [];
  const ps4RomPalette = romBuffers.ps4 ? extractMegaDrivePaletteStats(romBuffers.ps4) : [];

  const gen1Info = inspectPs2RemakeIso(ps2Gen1Iso);
  const gen2Info = inspectPs2RemakeIso(ps2Gen2Iso);
  const gen1Palette = gen1Info ? extractPs2IsoPaletteSample(ps2Gen1Iso, gen1Info.archives) : [];
  const gen2Palette = gen2Info ? extractPs2IsoPaletteSample(ps2Gen2Iso, gen2Info.archives) : [];
  const gen2RemakePalette = gen2Palette.length > 0 ? gen2Palette : gen1Palette;

  const packs = [
    {
      id: 'ps1',
      styleId: 1,
      flags: 0x01,
      bgMap: ([r, g, b]) => [r, g, b],
      sprMap: ([r, g, b]) => [clampU8(r * 1.05), clampU8(g * 1.05), clampU8(b * 1.05)]
    },
    {
      id: 'ps2',
      styleId: 2,
      flags: 0x02,
      // Cities & terrain: cool Motavia steel-blue/slate palette blended with extracted PS2 MD CRAM colors
      bgMap: (c) => {
        const base = [clampU8(c[0] * 0.68), clampU8(c[1] * 0.84 + 8), clampU8(c[2] * 1.08 + 26)];
        return nearestPaletteBlend(c, ps2RomPalette, base, 0.35);
      },
      sprMap: (c) => {
        const base = [clampU8(c[0] * 0.95 + 10), clampU8(c[1] * 0.95 + 8), clampU8(c[2] * 1.12 + 16)];
        return nearestPaletteBlend(c, ps2RomPalette, base, 0.25);
      }
    },
    {
      id: 'ps4',
      styleId: 3,
      flags: 0x04,
      // Cities & terrain: rich warm late-MD sandstone & emerald blended with extracted PS4 MD CRAM colors
      bgMap: (c) => {
        const base = [clampU8(c[0] * 1.08 + 14), clampU8(c[1] * 0.94 + 4), clampU8(c[2] * 0.78)];
        return nearestPaletteBlend(c, ps4RomPalette, base, 0.35);
      },
      sprMap: (c) => {
        const base = [clampU8(c[0] * 1.14 + 16), clampU8(c[1] * 1.02 + 8), clampU8(c[2] * 0.92)];
        return nearestPaletteBlend(c, ps4RomPalette, base, 0.25);
      }
    },
    {
      id: 'ps1_remake',
      styleId: 5,
      flags: 0x10,
      // Generation:1: clean pastel-emerald & warm fantasy stone (preserves neutral grays & natural greens)
      bgMap: ([r, g, b]) => [clampU8(r * 0.96 + 18), clampU8(g * 1.00 + 18), clampU8(b * 0.98 + 18)],
      sprMap: ([r, g, b]) => [clampU8(r * 1.06 + 14), clampU8(g * 1.04 + 12), clampU8(b * 1.04 + 14)]
    },
    {
      id: 'ps2_remake',
      styleId: 4,
      flags: 0x08,
      // Generation:2: crisp cool-silver/azure sci-fi cities + vibrant anime cel-shaded sprites
      bgMap: ([r, g, b]) => [clampU8(r * 0.88 + 18), clampU8(g * 0.94 + 20), clampU8(b * 1.04 + 24)],
      sprMap: ([r, g, b]) => [clampU8(r * 1.04 + 14), clampU8(g * 1.04 + 14), clampU8(b * 1.08 + 18)]
    },
    {
      id: 'classic',
      styleId: 6,
      flags: 0x20,
      // Classic (HD-2D): warm sunlit highlights + rich painterly contrast
      bgMap: ([r, g, b]) => [clampU8(r * 1.04 + 8), clampU8(g * 1.02 + 6), clampU8(b * 0.96 + 4)],
      sprMap: ([r, g, b]) => [clampU8(r * 1.08 + 10), clampU8(g * 1.06 + 8), clampU8(b * 1.02 + 6)]
    }
  ];

  const manifest = {
    version: 1,
    generatedAt: new Date().toISOString(),
    sources: {
      roms: romStats,
      ps2Generation1: gen1Info,
      ps2Generation2: gen2Info
    },
    packs: {}
  };

  // Load captured active PS1 VRAM tile dumps (if present locally) to build ALTX 16x16 tiles.bin
  const vramTiles = loadLocalVramTiles(path.dirname(outDir));

  for (const pk of packs) {
    const dir = path.join(outDir, pk.id);
    ensureDir(dir);
    const bgLut = base64.map(pk.bgMap);
    const sprLut = base64.map(pk.sprMap);
    const bin = buildPackBinary(pk.styleId, pk.flags, bgLut, sprLut);
    const binPath = path.join(dir, 'pack.bin');
    fs.writeFileSync(binPath, bin);
    let tilesFile = null;
    if (pk.id !== 'ps1' && vramTiles.length > 0) {
      const altx = buildAltxBinary(pk, vramTiles, bgLut, sprLut);
      fs.writeFileSync(path.join(dir, 'tiles.bin'), altx);
      tilesFile = `${pk.id}/tiles.bin`;
    }
    manifest.packs[pk.id] = {
      styleId: pk.styleId,
      flags: pk.flags,
      packFile: `${pk.id}/pack.bin`,
      ...(tilesFile ? { tilesFile, tileCount: vramTiles.length } : {}),
      sha256: sha256(bin)
    };
  }

  fs.writeFileSync(path.join(outDir, 'style_packs_manifest.json'), JSON.stringify(manifest, null, 2));

  // Document extracted material grammars (building, grass, sand, masonry, water, character) per style
  const grammars = {
    ps2: {
      romPaletteSampleCount: ps2RomPalette.length,
      building: 'teal-cyan metallic (#1C9CB8 / #60E0F0 / #0A3A4E)',
      grass: '16-bit dark-emerald stipple (#0E5012 / #1C8820 / #38C030)',
      masonry: 'interlocking L-shaped gray-blue with cyan seams (#9AA6B2 / #245C6E)',
      character: '16-bit MD cobalt/magenta/steel with #0C0E18 outline'
    },
    ps4: {
      romPaletteSampleCount: ps4RomPalette.length,
      building: 'warm sandstone/limestone masonry domes (#E8D0A0 / #BE9E70 / #6E583C)',
      grass: 'organic 16-bit meadow (#1E6814 / #349820 / #58C430)',
      masonry: 'multi-tone staggered cobblestone (#A4907E / #C4B09C / #3E3228)',
      character: 'late-MD warm multi-tone anime-pixel shading'
    },
    ps1_remake: {
      isoPresent: !!gen1Info,
      building: 'smooth mint-teal & silver sci-fi domes (#58C090 / #98E8B8)',
      grass: 'smooth painterly lawn gradient (#348E38 -> #52B24C)',
      masonry: 'smooth airbrushed futuristic gray plaza (#8E989E -> #869098)',
      character: 'cel-shaded anime proportions & soft highlights'
    },
    ps2_remake: {
      isoPresent: !!gen2Info,
      building: 'sleek cool-azure & silver sci-fi domes (#5898D8 / #A8D8F8)',
      grass: 'smooth cel-shaded emerald lawn',
      masonry: 'smooth cool-silver futuristic plaza (#929CA8)',
      character: 'vibrant anime cel-shaded sprite'
    },
    classic: {
      building: 'warm sunlit amber-terracotta with cool-indigo ambient occlusion',
      grass: 'painterly teal-emerald HD-2D meadow (#186444 / #288854 / #4CB868)',
      masonry: 'sunlit stone/earth pathway (#9C7450 / #BC9064 / #3E2C24)',
      character: 'high-contrast HD-2D pixel art with directional rim light'
    }
  };
  fs.writeFileSync(path.join(outDir, 'style_grammars.json'), JSON.stringify(grammars, null, 2));
  return manifest;
}

function loadLocalVramTiles(buildDir) {
  const dumpPaths = [
    path.join(buildDir, 'qa', 'camineet_tiles.json'),
    path.join(buildDir, 'qa', 'palma_tiles.json')
  ];
  const byHash = new Map();
  for (const p of dumpPaths) {
    if (!fs.existsSync(p)) continue;
    try {
      const d = JSON.parse(fs.readFileSync(p, 'utf8'));
      const cram = Array.isArray(d.cram) ? d.cram : [];
      for (const t of (d.tiles || [])) {
        // Skip HUD/font tiles (0..63) so UI text stays crisp
        if (t.idx < 64 || !t.hash || !t.hex || t.hex.length !== 64) continue;
        if (!byHash.has(t.hash)) {
          byHash.set(t.hash, {
            hash: t.hash,
            idx: t.idx,
            isSprite: t.idx >= 256,
            hex: t.hex,
            cram
          });
        }
      }
    } catch {
      // Ignore malformed local dump
    }
  }
  return [...byHash.values()].sort((a, b) => {
    const ha = BigInt('0x' + a.hash);
    const hb = BigInt('0x' + b.hash);
    return ha < hb ? -1 : (ha > hb ? 1 : 0);
  });
}

function decodeSmsTileIndices(hex) {
  const bytes = Buffer.from(hex, 'hex');
  const idx8 = new Uint8Array(64);
  for (let y = 0; y < 8; y++) {
    const b0 = bytes[y * 4];
    const b1 = bytes[y * 4 + 1];
    const b2 = bytes[y * 4 + 2];
    const b3 = bytes[y * 4 + 3];
    for (let x = 0; x < 8; x++) {
      const bit = 7 - x;
      const c = ((b0 >> bit) & 1) | (((b1 >> bit) & 1) << 1) | (((b2 >> bit) & 1) << 2) | (((b3 >> bit) & 1) << 3);
      idx8[y * 8 + x] = c;
    }
  }
  return idx8;
}

function upscaleEpx16(idx8) {
  const out = new Uint8Array(256);
  const at = (x, y) => idx8[Math.max(0, Math.min(7, y)) * 8 + Math.max(0, Math.min(7, x))];
  for (let y = 0; y < 8; y++) {
    for (let x = 0; x < 8; x++) {
      const P = at(x, y);
      const A = at(x, y - 1);
      const B = at(x + 1, y);
      const C = at(x - 1, y);
      const D = at(x, y + 1);
      let p0 = P, p1 = P, p2 = P, p3 = P;
      if (C === A && C !== D && A !== B) p0 = A;
      if (A === B && A !== C && B !== D) p1 = B;
      if (D === C && D !== B && C !== A) p2 = C;
      if (B === D && B !== A && D !== C) p3 = D;
      out[(y * 2) * 16 + (x * 2)] = p0;
      out[(y * 2) * 16 + (x * 2 + 1)] = p1;
      out[(y * 2 + 1) * 16 + (x * 2)] = p2;
      out[(y * 2 + 1) * 16 + (x * 2 + 1)] = p3;
    }
  }
  return out;
}

function smsColorRgb(v) {
  return [(v & 3) * 85, ((v >> 2) & 3) * 85, ((v >> 4) & 3) * 85];
}

function lerpRgb(a, b, num, den) {
  return [
    clampU8(a[0] + ((b[0] - a[0]) * num) / den),
    clampU8(a[1] + ((b[1] - a[1]) * num) / den),
    clampU8(a[2] + ((b[2] - a[2]) * num) / den)
  ];
}

function buildAltxBinary(pk, vramTiles, bgLut, sprLut) {
  const recSize = 12 + 1024;
  const buf = Buffer.alloc(12 + vramTiles.length * recSize);
  buf.write('ALTX', 0, 'ascii');
  buf.writeUInt32LE(1, 4);
  buf.writeUInt32LE(vramTiles.length, 8);

  let off = 12;
  for (const t of vramTiles) {
    const h = BigInt('0x' + t.hash);
    buf.writeBigUInt64LE(h, off);
    // True 24-bit RGBA8 style-native 16x16 art (flags = 0x01 BG / 0x02 Sprite)
    buf.writeUInt8(t.isSprite ? 0x02 : 0x01, off + 8);
    buf.writeUInt8(0, off + 9);
    buf.writeUInt8(0, off + 10);
    buf.writeUInt8(0, off + 11);

    const idx8 = decodeSmsTileIndices(t.hex);
    const palOffset = t.isSprite ? 16 : 0;
    let cntGreen = 0, cntGray = 0, cntBlue = 0, cntWarm = 0, cntDark = 0;
    const colorSet = new Set();
    for (let i = 0; i < 64; i++) {
      const ci = idx8[i];
      if (t.isSprite && ci === 0) continue;
      colorSet.add(ci);
      const [R, G, B] = smsColorRgb((t.cram[palOffset + ci] ?? 0) & 0x3F);
      if (R < 32 && G < 32 && B < 32) cntDark++;
      else if (G > R + 35 && G > B + 35) cntGreen++;
      else if (R >= 70 && G >= 70 && B >= 70 && Math.abs(R - B) <= 95 && Math.abs(R - G) <= 45) cntGray++;
      else if (B > R + 40 && B > G + 20) cntBlue++;
      else if (R > B + 40) cntWarm++;
    }
    const mat = t.isSprite ? 'sprite'
      : ((cntGreen >= 52 && cntDark === 0 && colorSet.size <= 3) ? 'grass'
        : ((cntGreen >= 16 && cntWarm === 0 && cntBlue <= 4) ? 'foliage'
          : ((cntGray >= 24 && cntGreen <= 4 && cntWarm === 0 && cntBlue <= 4) ? 'masonry'
            : ((cntBlue >= 24 && cntWarm === 0) ? 'water'
              : (cntWarm >= 4 ? 'warm_building' : 'generic')))));

    const idx16 = upscaleEpx16(idx8);
    let pixOff = off + 12;
    for (let y = 0; y < 16; y++) {
      for (let x = 0; x < 16; x++) {
        const ci = idx16[y * 16 + x];
        if (t.isSprite && ci === 0) {
          buf[pixOff++] = 0; buf[pixOff++] = 0; buf[pixOff++] = 0; buf[pixOff++] = 0;
          continue;
        }
        const orig = smsColorRgb((t.cram[palOffset + ci] ?? 0) & 0x3F);
        const n = ((x * 73856093) ^ (y * 19349663)) & 0xFF;
        let col = orig;

        if (mat === 'grass') {
          if (pk.id === 'ps2') {
            col = (n < 28) ? [44, 168, 40] : ((n > 224) ? [14, 102, 18] : [24, 136, 26]);
          } else if (pk.id === 'ps4') {
            const blade = ((x + y * 3) % 7 === 0) || (n < 36);
            col = blade ? [66, 152, 40] : ((n > 210) ? [22, 86, 18] : [38, 122, 28]);
          } else if (pk.id === 'ps1_remake' || pk.id === 'ps2_remake') {
            col = lerpRgb([68, 162, 72], [46, 128, 54], x + y, 30);
            if (n < 18) col = lerpRgb(col, [96, 192, 92], 1, 3);
          } else if (pk.id === 'classic') {
            col = lerpRgb([56, 168, 84], [20, 88, 58], y * 2 + x, 45);
            if (n < 24) col = [96, 200, 96];
          }
        } else if (mat === 'masonry') {
          if (pk.id === 'ps2') {
            const seam = (x === 0 || y === 0 || (x === 8 && y < 8) || (y === 8 && x >= 8));
            const bevel = (x === 1 || y === 1 || (x === 9 && y < 8) || (y === 9 && x >= 8));
            col = seam ? [66, 72, 82] : (bevel ? [176, 182, 192] : [138, 144, 154]);
          } else if (pk.id === 'ps4') {
            const row = Math.floor(y / 5);
            const bx = (x + (row & 1) * 4) % 8;
            const mortar = (y % 5 === 0) || (bx === 0);
            const hi = (y % 5 === 1) || (bx === 1);
            col = mortar ? [88, 70, 52] : (hi ? [216, 194, 158] : [186, 162, 126]);
          } else if (pk.id === 'ps1_remake' || pk.id === 'ps2_remake') {
            const seam = (x === 0 || y === 0);
            const hi = (x === 1 || y === 1);
            col = seam ? [92, 100, 110] : (hi ? [186, 194, 204] : [152, 160, 170]);
          } else if (pk.id === 'classic') {
            const row = Math.floor(y / 8);
            const bx = (x + row * 4) % 8;
            const seam = (y % 8 === 0) || (bx === 0);
            const hi = (y % 8 === 1) || (bx === 1);
            col = seam ? [58, 44, 38] : (hi ? [192, 150, 106] : [152, 114, 78]);
          }
        } else {
          const isGreen = (orig[1] > orig[0] + 35 && orig[1] > orig[2] + 35);
          const isWarm = (orig[0] > orig[2] + 40 && orig[0] > 80);
          const isBlue = (orig[2] > orig[0] + 35 && orig[2] > 80);
          const edgeT = (y === 0) || (idx16[(y - 1) * 16 + x] !== ci);
          const edgeL = (x === 0) || (idx16[y * 16 + (x - 1)] !== ci);
          const edgeB = (y === 15) || (idx16[(y + 1) * 16 + x] !== ci);
          const edgeR = (x === 15) || (idx16[y * 16 + (x + 1)] !== ci);

          if (isGreen) {
            const isDarkG = (orig[1] < 140);
            const isBrightG = (orig[1] >= 220 || orig[0] >= 60);
            if (pk.id === 'ps2') col = isDarkG ? [12, 74, 16] : (isBrightG ? [56, 184, 48] : [26, 138, 30]);
            else if (pk.id === 'ps4') col = isDarkG ? [16, 68, 16] : (isBrightG ? [74, 168, 44] : [40, 126, 30]);
            else if (pk.id === 'ps1_remake' || pk.id === 'ps2_remake') col = isDarkG ? [24, 92, 32] : (isBrightG ? [102, 206, 94] : [60, 158, 66]);
            else if (pk.id === 'classic') col = isDarkG ? [16, 66, 48] : (isBrightG ? [96, 198, 92] : [42, 140, 74]);
          } else if (isWarm && !t.isSprite) {
            const isHi = (orig[1] >= 170);
            if (pk.id === 'ps2') col = isHi ? [72, 152, 224] : [24, 82, 148];
            else if (pk.id === 'ps4') col = isHi ? [228, 208, 168] : [176, 148, 108];
            else if (pk.id === 'ps1_remake' || pk.id === 'ps2_remake') col = isHi ? [224, 232, 242] : [156, 172, 192];
            else if (pk.id === 'classic') col = isHi ? [244, 184, 88] : [204, 104, 48];
          } else if (isBlue && !t.isSprite) {
            if (pk.id === 'ps2') col = [32, 112, 196];
            else if (pk.id === 'ps4') col = [40, 116, 176];
            else if (pk.id === 'ps1_remake' || pk.id === 'ps2_remake') col = [56, 164, 228];
            else if (pk.id === 'classic') col = [28, 132, 156];
          } else if (t.isSprite) {
            col = [clampU8(orig[0] * 0.85 + 18), clampU8(orig[1] * 0.85 + 16), clampU8(orig[2] * 0.88 + 20)];
          }
          if (edgeT || edgeL) col = [clampU8(col[0] + 26), clampU8(col[1] + 24), clampU8(col[2] + 18)];
          else if (edgeB || edgeR) col = [clampU8(col[0] - 28), clampU8(col[1] - 26), clampU8(col[2] - 18)];
        }

        buf[pixOff++] = col[0];
        buf[pixOff++] = col[1];
        buf[pixOff++] = col[2];
        buf[pixOff++] = 255;
      }
    }
    off += recSize;
  }
  return buf;
}

if (import.meta.url === `file:///${process.argv[1].replace(/\\/g, '/')}`) {
  const args = process.argv.slice(2);
  const getArg = (flag) => {
    const idx = args.indexOf(flag);
    return idx >= 0 ? args[idx + 1] : null;
  };
  const manifest = extractStylePacks({
    ps2Gen1Iso: getArg('--ps2-gen1'),
    ps2Gen2Iso: getArg('--ps2-gen2')
  });
  console.log('[StylePacks] Generated packs:', Object.keys(manifest.packs).join(', '));
  if (manifest.sources.ps2Generation1) {
    console.log('[StylePacks] PS Generation 1 archives:', manifest.sources.ps2Generation1.archives.map(a => `${a.name}(${a.entryCount})`).join(', '));
  }
  if (manifest.sources.ps2Generation2) {
    console.log('[StylePacks] PS Generation 2 archives:', manifest.sources.ps2Generation2.archives.map(a => `${a.name}(${a.entryCount})`).join(', '));
  }
}
