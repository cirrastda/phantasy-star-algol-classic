/**
 * Zilog Z80 Instruction Decoder for Phantasy Star I (Sega Master System).
 * Decodes standard 8-bit opcodes, CB bit-ops, ED extended ops, and DD/FD (IX/IY) prefixed ops,
 * returning structured IR metadata (mnemonic, operands, byte length, control-flow kind, targets).
 */

const REG8 = ['B', 'C', 'D', 'E', 'H', 'L', '(HL)', 'A'];
const REG16_RP = ['BC', 'DE', 'HL', 'SP'];
const REG16_RP2 = ['BC', 'DE', 'HL', 'AF'];
const CC = ['NZ', 'Z', 'NC', 'C', 'PO', 'PE', 'P', 'M'];
const ALU_OPS = ['ADD A,', 'ADC A,', 'SUB', 'SBC A,', 'AND', 'XOR', 'OR', 'CP'];
const ROT_OPS = ['RLC', 'RRC', 'RL', 'RR', 'SLA', 'SRA', 'SLL', 'SRL'];

function hex8(v) {
  return `0x${(v & 0xff).toString(16).padStart(2, '0').toUpperCase()}`;
}

function hex16(v) {
  return `0x${(v & 0xffff).toString(16).padStart(4, '0').toUpperCase()}`;
}

function s8(v) {
  return v > 127 ? v - 256 : v;
}

function readU8(buf, pc) {
  return pc < buf.length ? buf[pc] : 0x00;
}

function readU16(buf, pc) {
  return readU8(buf, pc) | (readU8(buf, pc + 1) << 8);
}

function makeInsn(pc, length, buf, mnemonic, kind = 'normal', targets = [], meta = {}) {
  const bytes = Array.from(buf.subarray(pc, Math.min(buf.length, pc + length)));
  return {
    pc,
    length,
    bytes,
    mnemonic,
    kind, // 'normal' | 'jump' | 'cond_jump' | 'call' | 'cond_call' | 'ret' | 'cond_ret' | 'indirect_jump' | 'halt'
    targets,
    meta,
  };
}

function decodeCB(buf, pc, idxReg = null, disp = 0) {
  const op = readU8(buf, pc);
  const x = (op >> 6) & 3;
  const y = (op >> 3) & 7;
  const z = op & 7;
  const target = idxReg
    ? `(${idxReg}${disp >= 0 ? '+' : ''}${disp})`
    : REG8[z];
  if (x === 0) return `${ROT_OPS[y]} ${target}`;
  if (x === 1) return `BIT ${y}, ${target}`;
  if (x === 2) return `RES ${y}, ${target}`;
  return `SET ${y}, ${target}`;
}

function decodeED(buf, pc) {
  const op = readU8(buf, pc + 1);
  const x = (op >> 6) & 3;
  const y = (op >> 3) & 7;
  const z = op & 7;
  const p = y >> 1;
  const q = y & 1;

  if (x === 1) {
    if (z === 0) return makeInsn(pc, 2, buf, y === 6 ? 'IN (C)' : `IN ${REG8[y]}, (C)`);
    if (z === 1) return makeInsn(pc, 2, buf, y === 6 ? 'OUT (C), 0' : `OUT (C), ${REG8[y]}`);
    if (z === 2) return makeInsn(pc, 2, buf, q === 0 ? `SBC HL, ${REG16_RP[p]}` : `ADC HL, ${REG16_RP[p]}`);
    if (z === 3) {
      const nn = readU16(buf, pc + 2);
      return makeInsn(
        pc,
        4,
        buf,
        q === 0 ? `LD (${hex16(nn)}), ${REG16_RP[p]}` : `LD ${REG16_RP[p]}, (${hex16(nn)})`,
        'normal',
        [],
        { imm16: nn }
      );
    }
    if (z === 4) return makeInsn(pc, 2, buf, 'NEG');
    if (z === 5) return makeInsn(pc, 2, buf, y === 1 ? 'RETI' : 'RETN', 'ret');
    if (z === 6) {
      const modes = ['0', '0', '1', '2', '0', '0', '1', '2'];
      return makeInsn(pc, 2, buf, `IM ${modes[y]}`, 'normal', [], { im: Number(modes[y]) });
    }
    if (z === 7) {
      const misc = ['LD I, A', 'LD R, A', 'LD A, I', 'LD A, R', 'RRD', 'RLD', 'NOP', 'NOP'];
      return makeInsn(pc, 2, buf, misc[y]);
    }
  }

  if (x === 2 && z <= 3 && y >= 4) {
    const blockOps = [
      ['LDI', 'CPI', 'INI', 'OUTI'],
      ['LDD', 'CPD', 'IND', 'OUTD'],
      ['LDIR', 'CPIR', 'INIR', 'OTIR'],
      ['LDDR', 'CPDR', 'INDR', 'OTDR'],
    ];
    return makeInsn(pc, 2, buf, blockOps[y - 4][z]);
  }

  return makeInsn(pc, 2, buf, `DB 0xED, ${hex8(op)}`);
}

function decodeIndexed(buf, pc, idxReg) {
  const op = readU8(buf, pc + 1);
  if (op === 0xcb) {
    const d = s8(readU8(buf, pc + 2));
    const mnem = decodeCB(buf, pc + 3, idxReg, d);
    return makeInsn(pc, 4, buf, mnem, 'normal', [], { idxReg, disp: d });
  }
  if (op === 0x21) {
    const nn = readU16(buf, pc + 2);
    return makeInsn(pc, 4, buf, `LD ${idxReg}, ${hex16(nn)}`, 'normal', [], { idxReg, imm16: nn });
  }
  if (op === 0x22) {
    const nn = readU16(buf, pc + 2);
    return makeInsn(pc, 4, buf, `LD (${hex16(nn)}), ${idxReg}`, 'normal', [], { idxReg, imm16: nn });
  }
  if (op === 0x2a) {
    const nn = readU16(buf, pc + 2);
    return makeInsn(pc, 4, buf, `LD ${idxReg}, (${hex16(nn)})`, 'normal', [], { idxReg, imm16: nn });
  }
  if (op === 0x23) return makeInsn(pc, 2, buf, `INC ${idxReg}`);
  if (op === 0x2b) return makeInsn(pc, 2, buf, `DEC ${idxReg}`);
  if (op === 0xe1) return makeInsn(pc, 2, buf, `POP ${idxReg}`);
  if (op === 0xe5) return makeInsn(pc, 2, buf, `PUSH ${idxReg}`);
  if (op === 0xe9) return makeInsn(pc, 2, buf, `JP (${idxReg})`, 'indirect_jump');
  if (op === 0xf9) return makeInsn(pc, 2, buf, `LD SP, ${idxReg}`);
  if (op === 0x36) {
    const d = s8(readU8(buf, pc + 2));
    const n = readU8(buf, pc + 3);
    return makeInsn(pc, 4, buf, `LD (${idxReg}${d >= 0 ? '+' : ''}${d}), ${hex8(n)}`, 'normal', [], { idxReg, disp: d, imm8: n });
  }
  if (op === 0x34 || op === 0x35) {
    const d = s8(readU8(buf, pc + 2));
    return makeInsn(pc, 3, buf, `${op === 0x34 ? 'INC' : 'DEC'} (${idxReg}${d >= 0 ? '+' : ''}${d})`);
  }
  if ((op & 0xc7) === 0x46 && op !== 0x76) {
    const d = s8(readU8(buf, pc + 2));
    const r = REG8[(op >> 3) & 7];
    return makeInsn(pc, 3, buf, `LD ${r}, (${idxReg}${d >= 0 ? '+' : ''}${d})`);
  }
  if ((op & 0xf8) === 0x70 && op !== 0x76) {
    const d = s8(readU8(buf, pc + 2));
    const r = REG8[op & 7];
    return makeInsn(pc, 3, buf, `LD (${idxReg}${d >= 0 ? '+' : ''}${d}), ${r}`);
  }
  if ((op & 0xc7) === 0x86) {
    const d = s8(readU8(buf, pc + 2));
    const alu = ALU_OPS[(op >> 3) & 7];
    return makeInsn(pc, 3, buf, `${alu} (${idxReg}${d >= 0 ? '+' : ''}${d})`);
  }
  if ((op & 0xcf) === 0x09) {
    const rp = ['BC', 'DE', idxReg, 'SP'][(op >> 4) & 3];
    return makeInsn(pc, 2, buf, `ADD ${idxReg}, ${rp}`);
  }
  return makeInsn(pc, 2, buf, `${idxReg}_OP ${hex8(op)}`);
}

export function decodeZ80Instruction(buf, pc) {
  const op = readU8(buf, pc);

  if (op === 0xcb) {
    return makeInsn(pc, 2, buf, decodeCB(buf, pc + 1));
  }
  if (op === 0xed) {
    return decodeED(buf, pc);
  }
  if (op === 0xdd) {
    return decodeIndexed(buf, pc, 'IX');
  }
  if (op === 0xfd) {
    return decodeIndexed(buf, pc, 'IY');
  }

  const x = (op >> 6) & 3;
  const y = (op >> 3) & 7;
  const z = op & 7;
  const p = y >> 1;
  const q = y & 1;

  if (x === 0) {
    if (z === 0) {
      if (y === 0) return makeInsn(pc, 1, buf, 'NOP');
      if (y === 1) return makeInsn(pc, 1, buf, "EX AF, AF'");
      if (y === 2) {
        const d = s8(readU8(buf, pc + 1));
        const target = (pc + 2 + d) & 0xffff;
        return makeInsn(pc, 2, buf, `DJNZ ${hex16(target)}`, 'cond_jump', [target], { target });
      }
      if (y === 3) {
        const d = s8(readU8(buf, pc + 1));
        const target = (pc + 2 + d) & 0xffff;
        return makeInsn(pc, 2, buf, `JR ${hex16(target)}`, 'jump', [target], { target });
      }
      const d = s8(readU8(buf, pc + 1));
      const target = (pc + 2 + d) & 0xffff;
      return makeInsn(pc, 2, buf, `JR ${CC[y - 4]}, ${hex16(target)}`, 'cond_jump', [target], { cc: CC[y - 4], target });
    }
    if (z === 1) {
      if (q === 0) {
        const nn = readU16(buf, pc + 1);
        return makeInsn(pc, 3, buf, `LD ${REG16_RP[p]}, ${hex16(nn)}`, 'normal', [], { reg16: REG16_RP[p], imm16: nn });
      }
      return makeInsn(pc, 1, buf, `ADD HL, ${REG16_RP[p]}`);
    }
    if (z === 2) {
      if (p === 0) return makeInsn(pc, 1, buf, q === 0 ? 'LD (BC), A' : 'LD A, (BC)');
      if (p === 1) return makeInsn(pc, 1, buf, q === 0 ? 'LD (DE), A' : 'LD A, (DE)');
      const nn = readU16(buf, pc + 1);
      if (p === 2) return makeInsn(pc, 3, buf, q === 0 ? `LD (${hex16(nn)}), HL` : `LD HL, (${hex16(nn)})`, 'normal', [], { imm16: nn });
      return makeInsn(pc, 3, buf, q === 0 ? `LD (${hex16(nn)}), A` : `LD A, (${hex16(nn)})`, 'normal', [], { imm16: nn });
    }
    if (z === 3) return makeInsn(pc, 1, buf, `${q === 0 ? 'INC' : 'DEC'} ${REG16_RP[p]}`);
    if (z === 4) return makeInsn(pc, 1, buf, `INC ${REG8[y]}`);
    if (z === 5) return makeInsn(pc, 1, buf, `DEC ${REG8[y]}`);
    if (z === 6) {
      const n = readU8(buf, pc + 1);
      return makeInsn(pc, 2, buf, `LD ${REG8[y]}, ${hex8(n)}`, 'normal', [], { reg8: REG8[y], imm8: n });
    }
    const accOps = ['RLCA', 'RRCA', 'RLA', 'RRA', 'DAA', 'CPL', 'SCF', 'CCF'];
    return makeInsn(pc, 1, buf, accOps[y]);
  }

  if (x === 1) {
    if (z === 6 && y === 6) return makeInsn(pc, 1, buf, 'HALT', 'halt');
    return makeInsn(pc, 1, buf, `LD ${REG8[y]}, ${REG8[z]}`);
  }

  if (x === 2) {
    return makeInsn(pc, 1, buf, `${ALU_OPS[y]} ${REG8[z]}`);
  }

  // x === 3
  if (z === 0) return makeInsn(pc, 1, buf, `RET ${CC[y]}`, 'cond_ret', [], { cc: CC[y] });
  if (z === 1) {
    if (q === 0) return makeInsn(pc, 1, buf, `POP ${REG16_RP2[p]}`);
    if (p === 0) return makeInsn(pc, 1, buf, 'RET', 'ret');
    if (p === 1) return makeInsn(pc, 1, buf, 'EXX');
    if (p === 2) return makeInsn(pc, 1, buf, 'JP (HL)', 'indirect_jump');
    return makeInsn(pc, 1, buf, 'LD SP, HL');
  }
  if (z === 2) {
    const nn = readU16(buf, pc + 1);
    return makeInsn(pc, 3, buf, `JP ${CC[y]}, ${hex16(nn)}`, 'cond_jump', [nn], { cc: CC[y], target: nn });
  }
  if (z === 3) {
    if (y === 0) {
      const nn = readU16(buf, pc + 1);
      return makeInsn(pc, 3, buf, `JP ${hex16(nn)}`, 'jump', [nn], { target: nn });
    }
    if (y === 2) {
      const n = readU8(buf, pc + 1);
      return makeInsn(pc, 2, buf, `OUT (${hex8(n)}), A`, 'normal', [], { port: n });
    }
    if (y === 3) {
      const n = readU8(buf, pc + 1);
      return makeInsn(pc, 2, buf, `IN A, (${hex8(n)})`, 'normal', [], { port: n });
    }
    if (y === 4) return makeInsn(pc, 1, buf, 'EX (SP), HL');
    if (y === 5) return makeInsn(pc, 1, buf, 'EX DE, HL');
    if (y === 6) return makeInsn(pc, 1, buf, 'DI');
    if (y === 7) return makeInsn(pc, 1, buf, 'EI');
  }
  if (z === 4) {
    const nn = readU16(buf, pc + 1);
    return makeInsn(pc, 3, buf, `CALL ${CC[y]}, ${hex16(nn)}`, 'cond_call', [nn], { cc: CC[y], target: nn });
  }
  if (z === 5) {
    if (q === 0) return makeInsn(pc, 1, buf, `PUSH ${REG16_RP2[p]}`);
    if (p === 0) {
      const nn = readU16(buf, pc + 1);
      return makeInsn(pc, 3, buf, `CALL ${hex16(nn)}`, 'call', [nn], { target: nn });
    }
  }
  if (z === 6) {
    const n = readU8(buf, pc + 1);
    return makeInsn(pc, 2, buf, `${ALU_OPS[y]} ${hex8(n)}`, 'normal', [], { imm8: n });
  }
  if (z === 7) {
    const target = y * 8;
    return makeInsn(pc, 1, buf, `RST ${hex8(target)}`, 'call', [target], { target });
  }

  return makeInsn(pc, 1, buf, `DB ${hex8(op)}`);
}
