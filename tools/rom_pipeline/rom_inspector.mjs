import crypto from 'node:crypto';
import path from 'node:path';
import { isSmdInterleaved, deinterleaveSmd } from './smd_deinterleave.mjs';

const SIDECAR_EXTENSIONS = new Set(['.gsv', '.srm', '.sav', '.state', '.txt', '.md']);
const SMS_HEADER_OFFSETS = [0x7ff0, 0x3ff0, 0x1ff0];

function sha256(buf) {
  return crypto.createHash('sha256').update(buf).digest('hex');
}

function cleanAscii(buf) {
  return buf
    .toString('latin1')
    .replace(/[^\x20-\x7e]/g, ' ')
    .replace(/\s+/g, ' ')
    .trim();
}

function decodeSmsRegion(regionCode) {
  switch (regionCode) {
    case 3:
      return { region: 'Japan', languageHint: 'ja-JP', supportsFmYm2413: true };
    case 4:
      return { region: 'Export', languageHint: 'en-US', supportsFmYm2413: false };
    case 5:
      return { region: 'GG Japan', languageHint: 'ja-JP', supportsFmYm2413: false };
    case 6:
      return { region: 'GG Export', languageHint: 'en-US', supportsFmYm2413: false };
    case 7:
      return { region: 'GG International', languageHint: 'en-US', supportsFmYm2413: false };
    default:
      return { region: `Unknown(${regionCode})`, languageHint: 'unknown', supportsFmYm2413: false };
  }
}

function detectLanguageHint(filename, regionHint) {
  const lower = filename.toLowerCase();
  if (lower.includes('brazil') || lower.includes('(br)') || lower.includes('port') || lower.includes('pt-br')) {
    return 'pt-BR';
  }
  if (lower.includes('japan') || lower.includes('(jp)') || lower.includes('(j)')) {
    return 'ja-JP';
  }
  return regionHint;
}

function inspectSmsRom(buffer, filename) {
  let headerOffset = -1;
  for (const off of SMS_HEADER_OFFSETS) {
    if (off + 16 <= buffer.length && buffer.subarray(off, off + 8).toString('latin1') === 'TMR SEGA') {
      headerOffset = off;
      break;
    }
  }
  if (headerOffset === -1) {
    return null;
  }

  const checksum = buffer.readUInt16LE(headerOffset + 10);
  const prodLow = buffer[headerOffset + 12];
  const prodMid = buffer[headerOffset + 13];
  const prodHighVer = buffer[headerOffset + 14];
  const regionSize = buffer[headerOffset + 15];
  const regionCode = (regionSize >> 4) & 0x0f;
  const regionInfo = decodeSmsRegion(regionCode);

  const productCode = `${((prodHighVer >> 4) & 0x0f).toString(16)}${prodMid.toString(16).padStart(2, '0')}${prodLow
    .toString(16)
    .padStart(2, '0')}`.toUpperCase();

  const lowerName = filename.toLowerCase();
  const isPs1 =
    buffer.length === 524288 ||
    lowerName.includes('phantasy_star') ||
    lowerName.includes('phantasy star') ||
    lowerName.includes('ps1');

  const languageHint = detectLanguageHint(filename, regionInfo.languageHint);

  return {
    kind: 'rom',
    gameId: isPs1 ? 'ps1' : 'unknown_sms',
    title: isPs1 ? 'Phantasy Star I' : 'Unknown Master System ROM',
    platform: 'sms',
    cpu: 'z80',
    sourceFormat: 'sms',
    normalizedFormat: 'sms',
    deinterleaved: false,
    rawSize: buffer.length,
    normalizedSize: buffer.length,
    bankCount16KiB: buffer.length / 16384,
    headerOffset: `0x${headerOffset.toString(16).toUpperCase()}`,
    headerChecksum: `0x${checksum.toString(16).padStart(4, '0').toUpperCase()}`,
    productCode,
    region: regionInfo.region,
    supportsFmYm2413: regionInfo.supportsFmYm2413,
    languageHint,
    rawSha256: sha256(buffer),
    normalizedSha256: sha256(buffer),
    normalizedBuffer: buffer,
  };
}

function inspectMegaDriveRom(buffer, filename) {
  let normalizedBuffer = buffer;
  let sourceFormat = 'bin';
  let deinterleaved = false;

  if (isSmdInterleaved(buffer)) {
    normalizedBuffer = deinterleaveSmd(buffer);
    sourceFormat = 'smd';
    deinterleaved = true;
  }

  if (normalizedBuffer.length < 0x200) {
    return null;
  }

  const consoleName = cleanAscii(normalizedBuffer.subarray(0x100, 0x110));
  if (!consoleName.startsWith('SEGA')) {
    return null;
  }

  const copyright = cleanAscii(normalizedBuffer.subarray(0x110, 0x120));
  const domesticTitle = cleanAscii(normalizedBuffer.subarray(0x120, 0x150));
  const overseasTitle = cleanAscii(normalizedBuffer.subarray(0x150, 0x180));
  const productCode = cleanAscii(normalizedBuffer.subarray(0x180, 0x18e));
  const headerChecksum = normalizedBuffer.readUInt16BE(0x18e);
  const romStart = normalizedBuffer.readUInt32BE(0x1a0);
  const romEnd = normalizedBuffer.readUInt32BE(0x1a4);
  const regionStr = cleanAscii(normalizedBuffer.subarray(0x1f0, 0x200));

  const combinedTitle = `${domesticTitle} ${overseasTitle} ${productCode}`.toUpperCase();
  let gameId = 'unknown_md';
  let title = overseasTitle || domesticTitle || 'Unknown Mega Drive ROM';

  if (
    combinedTitle.includes('PHANTASY STAR 2') ||
    combinedTitle.includes('PHANTASY STAR II') ||
    productCode.includes('00005501') ||
    productCode.includes('00005502')
  ) {
    gameId = 'ps2';
    title = 'Phantasy Star II';
  } else if (
    combinedTitle.includes('END OF THE MILLENNIUM') ||
    combinedTitle.includes('PHANTASY STAR IV') ||
    combinedTitle.includes('PHANTASY STAR 4') ||
    productCode.includes('MK-1307') ||
    productCode.includes('G-5524')
  ) {
    gameId = 'ps4';
    title = 'Phantasy Star IV: The End of the Millennium';
  }

  const regionHint = regionStr.includes('J') && !regionStr.includes('U') ? 'ja-JP' : 'en-US';
  const languageHint = detectLanguageHint(filename, regionHint);

  return {
    kind: 'rom',
    gameId,
    title,
    platform: 'megadrive',
    cpu: 'm68k',
    sourceFormat,
    normalizedFormat: 'bin',
    deinterleaved,
    rawSize: buffer.length,
    normalizedSize: normalizedBuffer.length,
    consoleName,
    copyright,
    domesticTitle,
    overseasTitle,
    productCode,
    headerChecksum: `0x${headerChecksum.toString(16).padStart(4, '0').toUpperCase()}`,
    romRange: {
      start: `0x${romStart.toString(16).padStart(8, '0').toUpperCase()}`,
      end: `0x${romEnd.toString(16).padStart(8, '0').toUpperCase()}`,
    },
    region: regionStr || 'Unknown',
    languageHint,
    rawSha256: sha256(buffer),
    normalizedSha256: sha256(normalizedBuffer),
    normalizedBuffer,
  };
}

export function inspectRomBuffer(buffer, filename = 'unknown') {
  const ext = path.extname(filename).toLowerCase();
  if (SIDECAR_EXTENSIONS.has(ext)) {
    return {
      kind: 'ignored_sidecar',
      filename,
      extension: ext,
      rawSize: buffer.length,
      reason: 'Save/sidecar file ignored by ROM pipeline',
    };
  }

  const sms = inspectSmsRom(buffer, filename);
  if (sms) {
    return { filename, ...sms };
  }

  const md = inspectMegaDriveRom(buffer, filename);
  if (md) {
    return { filename, ...md };
  }

  return {
    kind: 'unrecognized',
    filename,
    rawSize: buffer.length,
    rawSha256: sha256(buffer),
    reason: 'No valid Master System (TMR SEGA) or Mega Drive (SEGA) header found',
  };
}
