/**
 * Motorola 68000 Instruction Decoder for Phantasy Star II & IV (Sega Mega Drive / Genesis).
 * Big-Endian 16-bit opcode word decoder with accurate Effective Address (EA) extension sizing
 * and control-flow classification for static recompilation CFG discovery.
 */

const BCC_NAMES = [
  'BRA', 'BSR', 'BHI', 'BLS', 'BCC', 'BCS', 'BNE', 'BEQ',
  'BVC', 'BVS', 'BPL', 'BMI', 'BGE', 'BLT', 'BGT', 'BLE',
];

const DBCC_NAMES = [
  'DBT', 'DBF', 'DBHI', 'DBLS', 'DBCC', 'DBCS', 'DBNE', 'DBEQ',
  'DBVC', 'DBVS', 'DBPL', 'DBMI', 'DBGE', 'DBLT', 'DBGT', 'DBLE',
];

const SIZE_SUFFIX = { 1: 'B', 2: 'W', 4: 'L' };

function hex16(v) {
  return `$${(v & 0xffff).toString(16).padStart(4, '0').toUpperCase()}`;
}

function hex32(v) {
  return `$${(v >>> 0).toString(16).padStart(8, '0').toUpperCase()}`;
}

function s8(v) {
  return v > 127 ? v - 256 : v;
}

function s16(v) {
  return v > 32767 ? v - 65536 : v;
}

function readU16BE(buf, pc) {
  if (pc + 2 > buf.length) return 0;
  return buf.readUInt16BE(pc);
}

function readU32BE(buf, pc) {
  if (pc + 4 > buf.length) return 0;
  return buf.readUInt32BE(pc);
}

/**
 * Decodes a 6-bit M68K Effective Address (mode, reg) starting at `extPc`.
 * Returns { text, extBytes, directTarget? }
 */
function decodeEA(buf, extPc, mode, reg, opSizeBytes = 2, insnPc = extPc - 2) {
  switch (mode) {
    case 0:
      return { text: `D${reg}`, extBytes: 0 };
    case 1:
      return { text: `A${reg}`, extBytes: 0 };
    case 2:
      return { text: `(A${reg})`, extBytes: 0 };
    case 3:
      return { text: `(A${reg})+`, extBytes: 0 };
    case 4:
      return { text: `-(A${reg})`, extBytes: 0 };
    case 5: {
      const disp = s16(readU16BE(buf, extPc));
      return { text: `(${disp >= 0 ? '' : '-'}${hex16(Math.abs(disp))},A${reg})`, extBytes: 2 };
    }
    case 6: {
      const ext = readU16BE(buf, extPc);
      const disp = s8(ext & 0xff);
      const xnType = ext & 0x8000 ? 'A' : 'D';
      const xnReg = (ext >> 12) & 7;
      const xnSize = ext & 0x0800 ? 'L' : 'W';
      return { text: `(${disp},A${reg},${xnType}${xnReg}.${xnSize})`, extBytes: 2 };
    }
    case 7: {
      switch (reg) {
        case 0: {
          const w = readU16BE(buf, extPc);
          return { text: `(${hex16(w)}).W`, extBytes: 2, directTarget: s16(w) >>> 0 };
        }
        case 1: {
          const l = readU32BE(buf, extPc);
          return { text: `(${hex32(l)}).L`, extBytes: 4, directTarget: l >>> 0 };
        }
        case 2: {
          const disp = s16(readU16BE(buf, extPc));
          const target = (extPc + disp) >>> 0;
          return { text: `(${hex32(target)},PC)`, extBytes: 2, directTarget: target };
        }
        case 3: {
          const ext = readU16BE(buf, extPc);
          const disp = s8(ext & 0xff);
          const xnType = ext & 0x8000 ? 'A' : 'D';
          const xnReg = (ext >> 12) & 7;
          const xnSize = ext & 0x0800 ? 'L' : 'W';
          return { text: `(${disp},PC,${xnType}${xnReg}.${xnSize})`, extBytes: 2 };
        }
        case 4: {
          if (opSizeBytes === 4) {
            const imm = readU32BE(buf, extPc);
            return { text: `#${hex32(imm)}`, extBytes: 4, imm };
          }
          const imm = readU16BE(buf, extPc);
          return { text: `#${hex16(opSizeBytes === 1 ? imm & 0xff : imm)}`, extBytes: 2, imm };
        }
        default:
          return { text: `EA(7,${reg})`, extBytes: 0 };
      }
    }
    default:
      return { text: `EA(${mode},${reg})`, extBytes: 0 };
  }
}

function makeInsn(pc, length, buf, mnemonic, kind = 'normal', targets = [], meta = {}) {
  const bytes = Array.from(buf.subarray(pc, Math.min(buf.length, pc + length)));
  return {
    pc,
    length,
    bytes,
    mnemonic,
    kind, // 'normal' | 'jump' | 'cond_jump' | 'call' | 'ret' | 'indirect_jump' | 'indirect_call' | 'halt'
    targets,
    meta,
  };
}

export function decodeM68kInstruction(buf, pc) {
  const op = readU16BE(buf, pc);
  const group = (op >> 12) & 0xf;

  // Group 0: Bit manipulation / Immediate ALU (ORI, ANDI, SUBI, ADDI, EORI, CMPI, BTST/BCHG/BCLR/BSET)
  if (group === 0x0) {
    const sub = (op >> 8) & 0xf;
    const immOps = { 0x0: 'ORI', 0x2: 'ANDI', 0x4: 'SUBI', 0x6: 'ADDI', 0xa: 'EORI', 0xc: 'CMPI' };
    if (sub in immOps) {
      const szBits = (op >> 6) & 3;
      const sz = szBits === 0 ? 1 : szBits === 1 ? 2 : 4;
      const immBytes = sz === 4 ? 4 : 2;
      const immVal = sz === 4 ? readU32BE(buf, pc + 2) : readU16BE(buf, pc + 2);
      const ea = decodeEA(buf, pc + 2 + immBytes, (op >> 3) & 7, op & 7, sz, pc);
      return makeInsn(
        pc,
        2 + immBytes + ea.extBytes,
        buf,
        `${immOps[sub]}.${SIZE_SUFFIX[sz]} #${sz === 4 ? hex32(immVal) : hex16(immVal)}, ${ea.text}`
      );
    }
    // Static bit ops: BTST/BCHG/BCLR/BSET #imm, <ea>
    if (sub === 0x8) {
      const bitOp = ['BTST', 'BCHG', 'BCLR', 'BSET'][(op >> 6) & 3];
      const bitNum = readU16BE(buf, pc + 2) & 0xff;
      const ea = decodeEA(buf, pc + 4, (op >> 3) & 7, op & 7, 1, pc);
      return makeInsn(pc, 4 + ea.extBytes, buf, `${bitOp} #${bitNum}, ${ea.text}`);
    }
    // Dynamic bit ops: BTST/BCHG/BCLR/BSET Dn, <ea>
    if ((op & 0x0100) !== 0) {
      const bitOp = ['BTST', 'BCHG', 'BCLR', 'BSET'][(op >> 6) & 3];
      const dn = (op >> 9) & 7;
      const ea = decodeEA(buf, pc + 2, (op >> 3) & 7, op & 7, 1, pc);
      return makeInsn(pc, 2 + ea.extBytes, buf, `${bitOp} D${dn}, ${ea.text}`);
    }
  }

  // Groups 1, 2, 3: MOVE.B, MOVE.L, MOVE.W (and MOVEA)
  if (group === 0x1 || group === 0x2 || group === 0x3) {
    const sz = group === 0x1 ? 1 : group === 0x2 ? 4 : 2;
    const srcMode = (op >> 3) & 7;
    const srcReg = op & 7;
    const dstReg = (op >> 9) & 7;
    const dstMode = (op >> 6) & 7;
    const src = decodeEA(buf, pc + 2, srcMode, srcReg, sz, pc);
    const dst = decodeEA(buf, pc + 2 + src.extBytes, dstMode, dstReg, sz, pc);
    const mnem = dstMode === 1 ? `MOVEA.${SIZE_SUFFIX[sz]}` : `MOVE.${SIZE_SUFFIX[sz]}`;
    return makeInsn(pc, 2 + src.extBytes + dst.extBytes, buf, `${mnem} ${src.text}, ${dst.text}`);
  }

  // Group 4: Miscellaneous (NOP, RTS, RTE, LEA, MOVEM, TST, CLR, JMP, JSR, SWAP, EXT, LINK, UNLK, TRAP)
  if (group === 0x4) {
    if (op === 0x4e71) return makeInsn(pc, 2, buf, 'NOP');
    if (op === 0x4e70) return makeInsn(pc, 2, buf, 'RESET');
    if (op === 0x4e72) return makeInsn(pc, 4, buf, `STOP #${hex16(readU16BE(buf, pc + 2))}`, 'halt');
    if (op === 0x4e73) return makeInsn(pc, 2, buf, 'RTE', 'ret');
    if (op === 0x4e75) return makeInsn(pc, 2, buf, 'RTS', 'ret');
    if (op === 0x4e77) return makeInsn(pc, 2, buf, 'RTR', 'ret');
    if ((op & 0xfff0) === 0x4e40) return makeInsn(pc, 2, buf, `TRAP #${op & 0xf}`);
    if ((op & 0xfff8) === 0x4e50) {
      const disp = s16(readU16BE(buf, pc + 2));
      return makeInsn(pc, 4, buf, `LINK A${op & 7}, #${disp}`);
    }
    if ((op & 0xfff8) === 0x4e58) return makeInsn(pc, 2, buf, `UNLK A${op & 7}`);
    if ((op & 0xfff8) === 0x4840) return makeInsn(pc, 2, buf, `SWAP D${op & 7}`);
    if ((op & 0xffc0) === 0x4e80 || (op & 0xffc0) === 0x4ec0) {
      const isJsr = (op & 0xffc0) === 0x4e80;
      const mode = (op >> 3) & 7;
      const reg = op & 7;
      const ea = decodeEA(buf, pc + 2, mode, reg, 4, pc);
      const isDirect = mode === 7 && (reg === 0 || reg === 1 || reg === 2);
      const kind = isJsr
        ? isDirect
          ? 'call'
          : 'indirect_call'
        : isDirect
        ? 'jump'
        : 'indirect_jump';
      const targets = isDirect && ea.directTarget !== undefined ? [ea.directTarget] : [];
      return makeInsn(pc, 2 + ea.extBytes, buf, `${isJsr ? 'JSR' : 'JMP'} ${ea.text}`, kind, targets);
    }
    // LEA <ea>, An
    if ((op & 0xf1c0) === 0x41c0) {
      const an = (op >> 9) & 7;
      const ea = decodeEA(buf, pc + 2, (op >> 3) & 7, op & 7, 4, pc);
      return makeInsn(pc, 2 + ea.extBytes, buf, `LEA ${ea.text}, A${an}`);
    }
    // MOVEM
    if ((op & 0xfb80) === 0x4880) {
      const dirMemToReg = (op & 0x0400) !== 0;
      const sz = (op & 0x0040) ? 'L' : 'W';
      const mask = readU16BE(buf, pc + 2);
      const ea = decodeEA(buf, pc + 4, (op >> 3) & 7, op & 7, sz === 'L' ? 4 : 2, pc);
      const mnem = dirMemToReg
        ? `MOVEM.${sz} ${ea.text}, #${hex16(mask)}`
        : `MOVEM.${sz} #${hex16(mask)}, ${ea.text}`;
      return makeInsn(pc, 4 + ea.extBytes, buf, mnem);
    }
    // TST <ea>
    if ((op & 0xff00) === 0x4a00) {
      const szBits = (op >> 6) & 3;
      const sz = szBits === 0 ? 1 : szBits === 1 ? 2 : 4;
      const ea = decodeEA(buf, pc + 2, (op >> 3) & 7, op & 7, sz, pc);
      return makeInsn(pc, 2 + ea.extBytes, buf, `TST.${SIZE_SUFFIX[sz]} ${ea.text}`);
    }
    // CLR / NEG / NOT <ea>
    if ((op & 0xff00) === 0x4200 || (op & 0xff00) === 0x4400 || (op & 0xff00) === 0x4600) {
      const name = (op & 0xff00) === 0x4200 ? 'CLR' : (op & 0xff00) === 0x4400 ? 'NEG' : 'NOT';
      const szBits = (op >> 6) & 3;
      const sz = szBits === 0 ? 1 : szBits === 1 ? 2 : 4;
      const ea = decodeEA(buf, pc + 2, (op >> 3) & 7, op & 7, sz, pc);
      return makeInsn(pc, 2 + ea.extBytes, buf, `${name}.${SIZE_SUFFIX[sz]} ${ea.text}`);
    }
    // MOVE to/from SR
    if ((op & 0xffc0) === 0x46c0) {
      const ea = decodeEA(buf, pc + 2, (op >> 3) & 7, op & 7, 2, pc);
      return makeInsn(pc, 2 + ea.extBytes, buf, `MOVE.W ${ea.text}, SR`);
    }
    if ((op & 0xffc0) === 0x40c0) {
      const ea = decodeEA(buf, pc + 2, (op >> 3) & 7, op & 7, 2, pc);
      return makeInsn(pc, 2 + ea.extBytes, buf, `MOVE.W SR, ${ea.text}`);
    }
  }

  // Group 5: ADDQ / SUBQ / Scc / DBcc
  if (group === 0x5) {
    if ((op & 0x00f8) === 0x00c8) {
      const cc = (op >> 8) & 0xf;
      const reg = op & 7;
      const disp = s16(readU16BE(buf, pc + 2));
      const target = (pc + 2 + disp) >>> 0;
      return makeInsn(pc, 4, buf, `${DBCC_NAMES[cc]} D${reg}, ${hex32(target)}`, 'cond_jump', [target], { target });
    }
    if ((op & 0x00c0) === 0x00c0) {
      const ea = decodeEA(buf, pc + 2, (op >> 3) & 7, op & 7, 1, pc);
      return makeInsn(pc, 2 + ea.extBytes, buf, `Scc ${ea.text}`);
    }
    const isSub = (op & 0x0100) !== 0;
    const imm = ((op >> 9) & 7) || 8;
    const szBits = (op >> 6) & 3;
    const sz = szBits === 0 ? 1 : szBits === 1 ? 2 : 4;
    const ea = decodeEA(buf, pc + 2, (op >> 3) & 7, op & 7, sz, pc);
    return makeInsn(pc, 2 + ea.extBytes, buf, `${isSub ? 'SUBQ' : 'ADDQ'}.${SIZE_SUFFIX[sz]} #${imm}, ${ea.text}`);
  }

  // Group 6: BRA / BSR / Bcc
  if (group === 0x6) {
    const cc = (op >> 8) & 0xf;
    const disp8 = s8(op & 0xff);
    let disp = disp8;
    let length = 2;
    let suffix = '.S';
    if (disp8 === 0) {
      disp = s16(readU16BE(buf, pc + 2));
      length = 4;
      suffix = '.W';
    }
    const target = (pc + 2 + disp) >>> 0;
    const kind = cc === 0 ? 'jump' : cc === 1 ? 'call' : 'cond_jump';
    return makeInsn(pc, length, buf, `${BCC_NAMES[cc]}${suffix} ${hex32(target)}`, kind, [target], { cc, target });
  }

  // Group 7: MOVEQ
  if (group === 0x7 && (op & 0x0100) === 0) {
    const dn = (op >> 9) & 7;
    const imm = s8(op & 0xff);
    return makeInsn(pc, 2, buf, `MOVEQ #${imm}, D${dn}`);
  }

  // Groups 8, 9, B, C, D: OR, SUB, CMP/EOR, AND, ADD
  if (group === 0x8 || group === 0x9 || group === 0xb || group === 0xc || group === 0xd) {
    const names = { 0x8: 'OR', 0x9: 'SUB', 0xb: 'CMP', 0xc: 'AND', 0xd: 'ADD' };
    const opmode = (op >> 6) & 7;
    const reg = (op >> 9) & 7;
    const sz = opmode === 0 || opmode === 4 ? 1 : opmode === 1 || opmode === 5 || opmode === 3 ? 2 : 4;
    const ea = decodeEA(buf, pc + 2, (op >> 3) & 7, op & 7, sz, pc);
    const isAddr = (group === 0x9 || group === 0xb || group === 0xd) && (opmode === 3 || opmode === 7);
    if (isAddr) {
      return makeInsn(pc, 2 + ea.extBytes, buf, `${names[group]}A.${sz === 2 ? 'W' : 'L'} ${ea.text}, A${reg}`);
    }
    const baseName = group === 0xb && opmode >= 4 ? 'EOR' : names[group];
    const dirToEa = opmode >= 4;
    const operands = dirToEa ? `D${reg}, ${ea.text}` : `${ea.text}, D${reg}`;
    return makeInsn(pc, 2 + ea.extBytes, buf, `${baseName}.${SIZE_SUFFIX[sz]} ${operands}`);
  }

  // Group E: Shift / Rotate
  if (group === 0xe) {
    const dir = (op & 0x0100) ? 'L' : 'R';
    if ((op & 0x00c0) === 0x00c0) {
      const shName = ['AS', 'LS', 'ROX', 'RO'][(op >> 9) & 3];
      const ea = decodeEA(buf, pc + 2, (op >> 3) & 7, op & 7, 2, pc);
      return makeInsn(pc, 2 + ea.extBytes, buf, `${shName}${dir}.W ${ea.text}`);
    }
    const szBits = (op >> 6) & 3;
    const sz = szBits === 0 ? 1 : szBits === 1 ? 2 : 4;
    const shName = ['AS', 'LS', 'ROX', 'RO'][(op >> 3) & 3];
    const isRegCount = (op & 0x0020) !== 0;
    const count = isRegCount ? `D${(op >> 9) & 7}` : `#${((op >> 9) & 7) || 8}`;
    return makeInsn(pc, 2, buf, `${shName}${dir}.${SIZE_SUFFIX[sz]} ${count}, D${op & 7}`);
  }

  return makeInsn(pc, 2, buf, `DC.W ${hex16(op)}`);
}
