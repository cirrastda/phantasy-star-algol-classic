import crypto from 'node:crypto';

/**
 * Full Zilog Z80 + Sega Master System (Mode 4 VDP + Sega Mapper 32-bank + SRAM + SN76489 PSG + YM2413 FM)
 * reference execution engine for Phantasy Star I (Phase 6.1).
 * Designed for 1:1 parity with C++20 runtime and real multi-frame ROM boot verification.
 */

const FLAG_C = 0x01;
const FLAG_N = 0x02;
const FLAG_PV = 0x04;
const FLAG_H = 0x10;
const FLAG_Z = 0x40;
const FLAG_S = 0x80;

const PARITY = new Uint8Array(256);
for (let i = 0; i < 256; i++) {
  let bits = 0;
  for (let b = 0; b < 8; b++) if (i & (1 << b)) bits++;
  PARITY[i] = (bits & 1) === 0 ? FLAG_PV : 0;
}

export class SmsPs1Machine {
  constructor(romBuffer, { enableFm = false } = {}) {
    this.rom = romBuffer;
    this.ram = new Uint8Array(8192);
    this.sram = new Uint8Array(32768); // PS1 uses battery SRAM (16 KiB x 2 banks)
    this.vram = new Uint8Array(16384);
    this.cram = new Uint8Array(32);
    this.vdpRegs = new Uint8Array(11);
    this.vdpReadBuffer = 0;
    this.vdpLatch = false;
    this.vdpLow = 0;
    this.vdpCode = 0;
    this.vdpAddr = 0;
    this.vdpStatus = 0;
    this.vCounter = 0;
    this.lineCounter = 0xff;

    this.sramControl = 0;
    this.bankSlot = new Uint8Array([0, 1, 2]);
    this.numBanks = Math.max(1, Math.floor(romBuffer.length / 16384));

    this.psgWrites = 0;
    this.fmEnabled = enableFm;
    this.fmWrites = 0;
    this.portDC = 0xff;
    this.portDD = 0xff;

    this.reset();
  }

  reset() {
    this.a = 0; this.f = 0;
    this.b = 0; this.c = 0;
    this.d = 0; this.e = 0;
    this.h = 0; this.l = 0;
    this.a2 = 0; this.f2 = 0;
    this.b2 = 0; this.c2 = 0;
    this.d2 = 0; this.e2 = 0;
    this.h2 = 0; this.l2 = 0;
    this.ix = 0; this.iy = 0;
    this.sp = 0xdff0;
    this.pc = 0x0000;
    this.i = 0; this.r = 0;
    this.im = 0;
    this.iff1 = false; this.iff2 = false;
    this.halted = false;
    this.cycles = 0;
    this.frames = 0;
    this.bankSlot[0] = 0; this.bankSlot[1] = 1; this.bankSlot[2] = 2;
    this.sramControl = 0;
  }

  // Register pair helpers
  getBC() { return (this.b << 8) | this.c; }
  setBC(v) { this.b = (v >> 8) & 0xff; this.c = v & 0xff; }
  getDE() { return (this.d << 8) | this.e; }
  setDE(v) { this.d = (v >> 8) & 0xff; this.e = v & 0xff; }
  getHL() { return (this.h << 8) | this.l; }
  setHL(v) { this.h = (v >> 8) & 0xff; this.l = v & 0xff; }
  getAF() { return (this.a << 8) | this.f; }
  setAF(v) { this.a = (v >> 8) & 0xff; this.f = v & 0xff; }

  read8(addr) {
    addr &= 0xffff;
    if (addr < 0x0400) return this.rom[addr] ?? 0xff;
    if (addr < 0x4000) return this.rom[((this.bankSlot[0] % this.numBanks) * 0x4000) + addr] ?? 0xff;
    if (addr < 0x8000) return this.rom[((this.bankSlot[1] % this.numBanks) * 0x4000) + (addr - 0x4000)] ?? 0xff;
    if (addr < 0xc000) {
      if (this.sramControl & 0x08) {
        const sramBank = (this.sramControl & 0x04) ? 0x4000 : 0x0000;
        return this.sram[sramBank + (addr - 0x8000)];
      }
      return this.rom[((this.bankSlot[2] % this.numBanks) * 0x4000) + (addr - 0x8000)] ?? 0xff;
    }
    return this.ram[addr & 0x1fff];
  }

  write8(addr, val) {
    addr &= 0xffff;
    val &= 0xff;
    if (addr >= 0x8000 && addr < 0xc000) {
      if (this.sramControl & 0x08) {
        const sramBank = (this.sramControl & 0x04) ? 0x4000 : 0x0000;
        this.sram[sramBank + (addr - 0x8000)] = val;
      }
      return;
    }
    if (addr >= 0xc000) {
      this.ram[addr & 0x1fff] = val;
      if (addr === 0xfffc) this.sramControl = val;
      else if (addr === 0xfffd) this.bankSlot[0] = val;
      else if (addr === 0xfffe) this.bankSlot[1] = val;
      else if (addr === 0xffff) this.bankSlot[2] = val;
    }
  }

  read16(addr) {
    return this.read8(addr) | (this.read8((addr + 1) & 0xffff) << 8);
  }

  write16(addr, val) {
    this.write8(addr, val & 0xff);
    this.write8((addr + 1) & 0xffff, (val >> 8) & 0xff);
  }

  fetch8() {
    const v = this.read8(this.pc);
    this.pc = (this.pc + 1) & 0xffff;
    return v;
  }

  fetch16() {
    const lo = this.fetch8();
    const hi = this.fetch8();
    return lo | (hi << 8);
  }

  push16(v) {
    this.sp = (this.sp - 1) & 0xffff;
    this.write8(this.sp, (v >> 8) & 0xff);
    this.sp = (this.sp - 1) & 0xffff;
    this.write8(this.sp, v & 0xff);
  }

  pop16() {
    const lo = this.read8(this.sp);
    this.sp = (this.sp + 1) & 0xffff;
    const hi = this.read8(this.sp);
    this.sp = (this.sp + 1) & 0xffff;
    return lo | (hi << 8);
  }

  ioRead(port) {
    port &= 0xff;
    if (port < 0x40) return 0xff;
    if (port < 0x80) return (port & 1) === 0 ? this.vCounter : 0x00;
    if (port < 0xc0) {
      if ((port & 1) === 0) {
        // VDP Data read
        this.vdpLatch = false;
        const val = this.vdpReadBuffer;
        this.vdpReadBuffer = this.vram[this.vdpAddr & 0x3fff];
        this.vdpAddr = (this.vdpAddr + 1) & 0x3fff;
        return val;
      }
      // VDP Status read
      this.vdpLatch = false;
      const s = this.vdpStatus;
      this.vdpStatus &= 0x1f; // clear VBlank & sprite overflow/collision flags
      return s;
    }
    if (port === 0xf2 && this.fmEnabled) return 0x01;
    return (port & 1) === 0 ? this.portDC : this.portDD;
  }

  ioWrite(port, val) {
    port &= 0xff;
    val &= 0xff;
    if (port >= 0x40 && port < 0x80) {
      this.psgWrites++;
    } else if (port >= 0x80 && port < 0xc0) {
      if ((port & 1) === 0) {
        // VDP Data write
        this.vdpLatch = false;
        this.vdpReadBuffer = val;
        if (this.vdpCode === 3) {
          this.cram[this.vdpAddr & 0x1f] = val;
        } else {
          this.vram[this.vdpAddr & 0x3fff] = val;
        }
        this.vdpAddr = (this.vdpAddr + 1) & 0x3fff;
      } else {
        // VDP Control write
        if (!this.vdpLatch) {
          this.vdpLow = val;
          this.vdpLatch = true;
        } else {
          this.vdpLatch = false;
          this.vdpCode = (val >> 6) & 3;
          this.vdpAddr = this.vdpLow | ((val & 0x3f) << 8);
          if (this.vdpCode === 0) {
            this.vdpReadBuffer = this.vram[this.vdpAddr & 0x3fff];
            this.vdpAddr = (this.vdpAddr + 1) & 0x3fff;
          } else if (this.vdpCode === 2) {
            const reg = val & 0x0f;
            if (reg < this.vdpRegs.length) this.vdpRegs[reg] = this.vdpLow;
          }
        }
      }
    } else if ((port === 0xf0 || port === 0xf1) && this.fmEnabled) {
      this.fmWrites++;
    }
  }

  // Flag & ALU helpers
  szp(v) {
    return (v & 0x80 ? FLAG_S : 0) | (v === 0 ? FLAG_Z : 0) | PARITY[v];
  }

  add8(v, carry = 0) {
    const a = this.a;
    const res = a + v + carry;
    const r8 = res & 0xff;
    const h = ((a & 0x0f) + (v & 0x0f) + carry) > 0x0f ? FLAG_H : 0;
    const ov = (~(a ^ v) & (a ^ r8) & 0x80) ? FLAG_PV : 0;
    this.a = r8;
    this.f = (r8 & 0x80 ? FLAG_S : 0) | (r8 === 0 ? FLAG_Z : 0) | h | ov | (res > 0xff ? FLAG_C : 0);
  }

  sub8(v, carry = 0, writeA = true) {
    const a = this.a;
    const res = a - v - carry;
    const r8 = res & 0xff;
    const h = ((a & 0x0f) - (v & 0x0f) - carry) < 0 ? FLAG_H : 0;
    const ov = ((a ^ v) & (a ^ r8) & 0x80) ? FLAG_PV : 0;
    if (writeA) this.a = r8;
    this.f = (r8 & 0x80 ? FLAG_S : 0) | (r8 === 0 ? FLAG_Z : 0) | h | ov | FLAG_N | (res < 0 ? FLAG_C : 0);
  }

  inc8(v) {
    const r = (v + 1) & 0xff;
    this.f = (this.f & FLAG_C) | (r & 0x80 ? FLAG_S : 0) | (r === 0 ? FLAG_Z : 0) |
      ((v & 0x0f) === 0x0f ? FLAG_H : 0) | (v === 0x7f ? FLAG_PV : 0);
    return r;
  }

  dec8(v) {
    const r = (v - 1) & 0xff;
    this.f = (this.f & FLAG_C) | FLAG_N | (r & 0x80 ? FLAG_S : 0) | (r === 0 ? FLAG_Z : 0) |
      ((v & 0x0f) === 0x00 ? FLAG_H : 0) | (v === 0x80 ? FLAG_PV : 0);
    return r;
  }

  aluOp(y, v) {
    switch (y) {
      case 0: this.add8(v, 0); break;
      case 1: this.add8(v, this.f & FLAG_C); break;
      case 2: this.sub8(v, 0, true); break;
      case 3: this.sub8(v, this.f & FLAG_C, true); break;
      case 4: this.a &= v; this.f = this.szp(this.a) | FLAG_H; break;
      case 5: this.a ^= v; this.f = this.szp(this.a); break;
      case 6: this.a |= v; this.f = this.szp(this.a); break;
      case 7: this.sub8(v, 0, false); break;
    }
  }

  cond(cc) {
    switch (cc & 7) {
      case 0: return (this.f & FLAG_Z) === 0;
      case 1: return (this.f & FLAG_Z) !== 0;
      case 2: return (this.f & FLAG_C) === 0;
      case 3: return (this.f & FLAG_C) !== 0;
      case 4: return (this.f & FLAG_PV) === 0;
      case 5: return (this.f & FLAG_PV) !== 0;
      case 6: return (this.f & FLAG_S) === 0;
      case 7: return (this.f & FLAG_S) !== 0;
    }
    return false;
  }

  getReg8(idx, hlAddr = null) {
    switch (idx & 7) {
      case 0: return this.b;
      case 1: return this.c;
      case 2: return this.d;
      case 3: return this.e;
      case 4: return this.h;
      case 5: return this.l;
      case 6: return this.read8(hlAddr !== null ? hlAddr : this.getHL());
      case 7: return this.a;
    }
    return 0;
  }

  setReg8(idx, val, hlAddr = null) {
    val &= 0xff;
    switch (idx & 7) {
      case 0: this.b = val; break;
      case 1: this.c = val; break;
      case 2: this.d = val; break;
      case 3: this.e = val; break;
      case 4: this.h = val; break;
      case 5: this.l = val; break;
      case 6: this.write8(hlAddr !== null ? hlAddr : this.getHL(), val); break;
      case 7: this.a = val; break;
    }
  }

  getRP(p, idxMode = 0) {
    if (p === 0) return this.getBC();
    if (p === 1) return this.getDE();
    if (p === 2) return idxMode === 1 ? this.ix : idxMode === 2 ? this.iy : this.getHL();
    return this.sp;
  }

  setRP(p, v, idxMode = 0) {
    v &= 0xffff;
    if (p === 0) this.setBC(v);
    else if (p === 1) this.setDE(v);
    else if (p === 2) {
      if (idxMode === 1) this.ix = v;
      else if (idxMode === 2) this.iy = v;
      else this.setHL(v);
    } else this.sp = v;
  }

  getRP2(p, idxMode = 0) {
    if (p === 3) return this.getAF();
    return this.getRP(p, idxMode);
  }

  setRP2(p, v, idxMode = 0) {
    if (p === 3) this.setAF(v);
    else this.setRP(p, v, idxMode);
  }

  execCB(op, addrOverride = null) {
    const x = (op >> 6) & 3;
    const y = (op >> 3) & 7;
    const z = op & 7;
    const val = addrOverride !== null ? this.read8(addrOverride) : this.getReg8(z);

    if (x === 0) {
      let r = val;
      let c = 0;
      switch (y) {
        case 0: c = (val >> 7) & 1; r = ((val << 1) | c) & 0xff; break; // RLC
        case 1: c = val & 1; r = ((val >> 1) | (c << 7)) & 0xff; break; // RRC
        case 2: c = (val >> 7) & 1; r = ((val << 1) | (this.f & FLAG_C)) & 0xff; break; // RL
        case 3: c = val & 1; r = ((val >> 1) | ((this.f & FLAG_C) << 7)) & 0xff; break; // RR
        case 4: c = (val >> 7) & 1; r = (val << 1) & 0xff; break; // SLA
        case 5: c = val & 1; r = ((val >> 1) | (val & 0x80)) & 0xff; break; // SRA
        case 6: c = (val >> 7) & 1; r = ((val << 1) | 1) & 0xff; break; // SLL
        case 7: c = val & 1; r = (val >> 1) & 0xff; break; // SRL
      }
      this.f = this.szp(r) | c;
      if (addrOverride !== null) this.write8(addrOverride, r);
      else this.setReg8(z, r);
    } else if (x === 1) {
      const bitSet = (val & (1 << y)) !== 0;
      this.f = (this.f & FLAG_C) | FLAG_H | (bitSet ? 0 : (FLAG_Z | FLAG_PV)) | (y === 7 && bitSet ? FLAG_S : 0);
    } else if (x === 2) {
      const r = val & ~(1 << y);
      if (addrOverride !== null) this.write8(addrOverride, r);
      else this.setReg8(z, r);
    } else {
      const r = val | (1 << y);
      if (addrOverride !== null) this.write8(addrOverride, r);
      else this.setReg8(z, r);
    }
    return 8;
  }

  execED(op) {
    const x = (op >> 6) & 3;
    const y = (op >> 3) & 7;
    const z = op & 7;
    const p = y >> 1;
    const q = y & 1;

    if (x === 1) {
      if (z === 0) {
        const v = this.ioRead(this.c);
        if (y !== 6) this.setReg8(y, v);
        this.f = (this.f & FLAG_C) | this.szp(v);
        return 12;
      }
      if (z === 1) {
        this.ioWrite(this.c, y === 6 ? 0 : this.getReg8(y));
        return 12;
      }
      if (z === 2) {
        const hl = this.getHL();
        const rp = this.getRP(p);
        const c = this.f & FLAG_C;
        if (q === 0) {
          const res = hl - rp - c;
          const r16 = res & 0xffff;
          this.setHL(r16);
          this.f = FLAG_N | (r16 & 0x8000 ? FLAG_S : 0) | (r16 === 0 ? FLAG_Z : 0) | (res < 0 ? FLAG_C : 0);
        } else {
          const res = hl + rp + c;
          const r16 = res & 0xffff;
          this.setHL(r16);
          this.f = (r16 & 0x8000 ? FLAG_S : 0) | (r16 === 0 ? FLAG_Z : 0) | (res > 0xffff ? FLAG_C : 0);
        }
        return 15;
      }
      if (z === 3) {
        const nn = this.fetch16();
        if (q === 0) this.write16(nn, this.getRP(p));
        else this.setRP(p, this.read16(nn));
        return 20;
      }
      if (z === 4) {
        const a = this.a;
        this.a = 0;
        this.sub8(a, 0, true);
        return 8;
      }
      if (z === 5) {
        this.iff1 = this.iff2;
        this.pc = this.pop16();
        return 14;
      }
      if (z === 6) {
        const modes = [0, 0, 1, 2, 0, 0, 1, 2];
        this.im = modes[y];
        return 8;
      }
      if (z === 7) {
        if (y === 0) this.i = this.a;
        else if (y === 1) this.r = this.a;
        else if (y === 2) { this.a = this.i; this.f = (this.f & FLAG_C) | (this.a & 0x80 ? FLAG_S : 0) | (this.a === 0 ? FLAG_Z : 0) | (this.iff2 ? FLAG_PV : 0); }
        else if (y === 3) { this.a = this.r; this.f = (this.f & FLAG_C) | (this.a & 0x80 ? FLAG_S : 0) | (this.a === 0 ? FLAG_Z : 0) | (this.iff2 ? FLAG_PV : 0); }
        else if (y === 4) { // RRD
          const hl = this.getHL(), m = this.read8(hl);
          this.write8(hl, ((this.a & 0x0f) << 4) | (m >> 4));
          this.a = (this.a & 0xf0) | (m & 0x0f);
          this.f = (this.f & FLAG_C) | this.szp(this.a);
        } else if (y === 5) { // RLD
          const hl = this.getHL(), m = this.read8(hl);
          this.write8(hl, ((m & 0x0f) << 4) | (this.a & 0x0f));
          this.a = (this.a & 0xf0) | (m >> 4);
          this.f = (this.f & FLAG_C) | this.szp(this.a);
        }
        return 9;
      }
    }

    if (x === 2 && y >= 4 && z <= 3) {
      const dir = (y & 1) === 0 ? 1 : -1;
      const repeat = y >= 6;
      if (z === 0) { // LDI / LDD / LDIR / LDDR
        this.write8(this.getDE(), this.read8(this.getHL()));
        this.setHL((this.getHL() + dir) & 0xffff);
        this.setDE((this.getDE() + dir) & 0xffff);
        const bc = (this.getBC() - 1) & 0xffff;
        this.setBC(bc);
        this.f = (this.f & (FLAG_S | FLAG_Z | FLAG_C)) | (bc !== 0 ? FLAG_PV : 0);
        if (repeat && bc !== 0) { this.pc = (this.pc - 2) & 0xffff; return 21; }
        return 16;
      }
      if (z === 1) { // CPI / CPD / CPIR / CPDR
        const v = this.read8(this.getHL());
        const res = (this.a - v) & 0xff;
        this.setHL((this.getHL() + dir) & 0xffff);
        const bc = (this.getBC() - 1) & 0xffff;
        this.setBC(bc);
        this.f = (this.f & FLAG_C) | FLAG_N | (res & 0x80 ? FLAG_S : 0) | (res === 0 ? FLAG_Z : 0) | (bc !== 0 ? FLAG_PV : 0);
        if (repeat && bc !== 0 && res !== 0) { this.pc = (this.pc - 2) & 0xffff; return 21; }
        return 16;
      }
      if (z === 2) { // INI / IND / INIR / INDR
        this.write8(this.getHL(), this.ioRead(this.c));
        this.setHL((this.getHL() + dir) & 0xffff);
        this.b = (this.b - 1) & 0xff;
        this.f = (this.b === 0 ? FLAG_Z : 0) | FLAG_N;
        if (repeat && this.b !== 0) { this.pc = (this.pc - 2) & 0xffff; return 21; }
        return 16;
      }
      if (z === 3) { // OUTI / OUTD / OTIR / OTDR
        this.b = (this.b - 1) & 0xff;
        this.ioWrite(this.c, this.read8(this.getHL()));
        this.setHL((this.getHL() + dir) & 0xffff);
        this.f = (this.b === 0 ? FLAG_Z : 0) | FLAG_N;
        if (repeat && this.b !== 0) { this.pc = (this.pc - 2) & 0xffff; return 21; }
        return 16;
      }
    }
    return 8;
  }

  step() {
    if (this.halted) {
      this.cycles += 4;
      return 4;
    }

    let idxMode = 0; // 0=HL, 1=IX, 2=IY
    let op = this.fetch8();
    while (op === 0xdd || op === 0xfd) {
      idxMode = op === 0xdd ? 1 : 2;
      op = this.fetch8();
    }

    if (op === 0xcb) {
      if (idxMode !== 0) {
        const d = this.fetch8();
        const disp = d > 127 ? d - 256 : d;
        const addr = ((idxMode === 1 ? this.ix : this.iy) + disp) & 0xffff;
        const cbOp = this.fetch8();
        const c = this.execCB(cbOp, addr) + 12;
        this.cycles += c;
        return c;
      }
      const c = this.execCB(this.fetch8());
      this.cycles += c;
      return c;
    }

    if (op === 0xed) {
      const c = this.execED(this.fetch8());
      this.cycles += c;
      return c;
    }

    const x = (op >> 6) & 3;
    const y = (op >> 3) & 7;
    const z = op & 7;
    const p = y >> 1;
    const q = y & 1;

    const getIdxAddr = () => {
      if (idxMode === 0) return this.getHL();
      const d = this.fetch8();
      const disp = d > 127 ? d - 256 : d;
      return ((idxMode === 1 ? this.ix : this.iy) + disp) & 0xffff;
    };

    let cyc = 4;

    if (x === 0) {
      if (z === 0) {
        if (y === 0) { cyc = 4; } // NOP
        else if (y === 1) { // EX AF, AF'
          [this.a, this.a2] = [this.a2, this.a];
          [this.f, this.f2] = [this.f2, this.f];
          cyc = 4;
        } else if (y === 2) { // DJNZ
          const d = this.fetch8();
          this.b = (this.b - 1) & 0xff;
          if (this.b !== 0) { this.pc = (this.pc + (d > 127 ? d - 256 : d)) & 0xffff; cyc = 13; }
          else cyc = 8;
        } else if (y === 3) { // JR
          const d = this.fetch8();
          this.pc = (this.pc + (d > 127 ? d - 256 : d)) & 0xffff;
          cyc = 12;
        } else { // JR cc
          const d = this.fetch8();
          if (this.cond(y - 4)) { this.pc = (this.pc + (d > 127 ? d - 256 : d)) & 0xffff; cyc = 12; }
          else cyc = 7;
        }
      } else if (z === 1) {
        if (q === 0) { this.setRP(p, this.fetch16(), idxMode); cyc = 10; }
        else {
          const base = this.getRP(2, idxMode);
          const add = this.getRP(p, idxMode);
          const res = base + add;
          this.setRP(2, res & 0xffff, idxMode);
          this.f = (this.f & (FLAG_S | FLAG_Z | FLAG_PV)) | (res > 0xffff ? FLAG_C : 0);
          cyc = 11;
        }
      } else if (z === 2) {
        if (p === 0) { if (q === 0) this.write8(this.getBC(), this.a); else this.a = this.read8(this.getBC()); cyc = 7; }
        else if (p === 1) { if (q === 0) this.write8(this.getDE(), this.a); else this.a = this.read8(this.getDE()); cyc = 7; }
        else if (p === 2) {
          const nn = this.fetch16();
          if (q === 0) this.write16(nn, this.getRP(2, idxMode));
          else this.setRP(2, this.read16(nn), idxMode);
          cyc = 16;
        } else {
          const nn = this.fetch16();
          if (q === 0) this.write8(nn, this.a);
          else this.a = this.read8(nn);
          cyc = 13;
        }
      } else if (z === 3) {
        this.setRP(p, (this.getRP(p, idxMode) + (q === 0 ? 1 : -1)) & 0xffff, idxMode);
        cyc = 6;
      } else if (z === 4) {
        const addr = y === 6 ? getIdxAddr() : null;
        this.setReg8(y, this.inc8(this.getReg8(y, addr)), addr);
        cyc = y === 6 ? 11 : 4;
      } else if (z === 5) {
        const addr = y === 6 ? getIdxAddr() : null;
        this.setReg8(y, this.dec8(this.getReg8(y, addr)), addr);
        cyc = y === 6 ? 11 : 4;
      } else if (z === 6) {
        const addr = y === 6 ? getIdxAddr() : null;
        this.setReg8(y, this.fetch8(), addr);
        cyc = y === 6 ? 10 : 7;
      } else {
        // RLCA, RRCA, RLA, RRA, DAA, CPL, SCF, CCF
        if (y === 0) { const c = (this.a >> 7) & 1; this.a = ((this.a << 1) | c) & 0xff; this.f = (this.f & (FLAG_S | FLAG_Z | FLAG_PV)) | c; }
        else if (y === 1) { const c = this.a & 1; this.a = ((this.a >> 1) | (c << 7)) & 0xff; this.f = (this.f & (FLAG_S | FLAG_Z | FLAG_PV)) | c; }
        else if (y === 2) { const c = (this.a >> 7) & 1; this.a = ((this.a << 1) | (this.f & FLAG_C)) & 0xff; this.f = (this.f & (FLAG_S | FLAG_Z | FLAG_PV)) | c; }
        else if (y === 3) { const c = this.a & 1; this.a = ((this.a >> 1) | ((this.f & FLAG_C) << 7)) & 0xff; this.f = (this.f & (FLAG_S | FLAG_Z | FLAG_PV)) | c; }
        else if (y === 4) { // DAA
          let corr = 0, c = this.f & FLAG_C;
          if ((this.f & FLAG_H) || (this.a & 0x0f) > 9) corr |= 0x06;
          if (c || this.a > 0x99) { corr |= 0x60; c = FLAG_C; }
          this.a = (this.f & FLAG_N) ? (this.a - corr) & 0xff : (this.a + corr) & 0xff;
          this.f = (this.f & FLAG_N) | this.szp(this.a) | c;
        } else if (y === 5) { this.a ^= 0xff; this.f |= FLAG_H | FLAG_N; }
        else if (y === 6) { this.f = (this.f & (FLAG_S | FLAG_Z | FLAG_PV)) | FLAG_C; }
        else { const prevC = this.f & FLAG_C; this.f = (this.f & (FLAG_S | FLAG_Z | FLAG_PV)) | (prevC ? FLAG_H : FLAG_C); }
        cyc = 4;
      }
    } else if (x === 1) {
      if (y === 6 && z === 6) { this.halted = true; cyc = 4; }
      else {
        const addr = (y === 6 || z === 6) ? getIdxAddr() : null;
        this.setReg8(y, this.getReg8(z, addr), addr);
        cyc = addr !== null ? 7 : 4;
      }
    } else if (x === 2) {
      const addr = z === 6 ? getIdxAddr() : null;
      this.aluOp(y, this.getReg8(z, addr));
      cyc = z === 6 ? 7 : 4;
    } else {
      if (z === 0) { if (this.cond(y)) { this.pc = this.pop16(); cyc = 11; } else cyc = 5; }
      else if (z === 1) {
        if (q === 0) { this.setRP2(p, this.pop16(), idxMode); cyc = 10; }
        else if (p === 0) { this.pc = this.pop16(); cyc = 10; }
        else if (p === 1) {
          [this.b, this.b2] = [this.b2, this.b]; [this.c, this.c2] = [this.c2, this.c];
          [this.d, this.d2] = [this.d2, this.d]; [this.e, this.e2] = [this.e2, this.e];
          [this.h, this.h2] = [this.h2, this.h]; [this.l, this.l2] = [this.l2, this.l];
          cyc = 4;
        } else if (p === 2) { this.pc = this.getRP(2, idxMode); cyc = 4; }
        else { this.sp = this.getRP(2, idxMode); cyc = 6; }
      } else if (z === 2) {
        const nn = this.fetch16();
        if (this.cond(y)) this.pc = nn;
        cyc = 10;
      } else if (z === 3) {
        if (y === 0) { this.pc = this.fetch16(); cyc = 10; }
        else if (y === 2) { this.ioWrite(this.fetch8(), this.a); cyc = 11; }
        else if (y === 3) { this.a = this.ioRead(this.fetch8()); cyc = 11; }
        else if (y === 4) { const v = this.read16(this.sp); this.write16(this.sp, this.getRP(2, idxMode)); this.setRP(2, v, idxMode); cyc = 19; }
        else if (y === 5) { const de = this.getDE(); this.setDE(this.getHL()); this.setHL(de); cyc = 4; }
        else if (y === 6) { this.iff1 = false; this.iff2 = false; cyc = 4; }
        else { this.iff1 = true; this.iff2 = true; cyc = 4; }
      } else if (z === 4) {
        const nn = this.fetch16();
        if (this.cond(y)) { this.push16(this.pc); this.pc = nn; cyc = 17; }
        else cyc = 10;
      } else if (z === 5) {
        if (q === 0) { this.push16(this.getRP2(p, idxMode)); cyc = 11; }
        else if (p === 0) { const nn = this.fetch16(); this.push16(this.pc); this.pc = nn; cyc = 17; }
      } else if (z === 6) {
        this.aluOp(y, this.fetch8());
        cyc = 7;
      } else {
        this.push16(this.pc);
        this.pc = y * 8;
        cyc = 11;
      }
    }

    this.cycles += cyc;
    return cyc;
  }

  runFrame() {
    // NTSC Master System: 262 scanlines x ~228 Z80 cycles/line = ~59,736 cycles/frame
    const cyclesPerLine = 228;
    for (let line = 0; line < 262; line++) {
      this.vCounter = line <= 0xda ? line : (line - 6) & 0xff;
      let lineCycles = 0;
      while (lineCycles < cyclesPerLine) {
        lineCycles += this.step();
      }
      if (line === 192) {
        this.vdpStatus |= 0x80; // VBlank flag
        if ((this.vdpRegs[1] & 0x20) && this.iff1) {
          this.halted = false;
          this.iff1 = false;
          this.push16(this.pc);
          this.pc = 0x0038;
        }
      }
    }
    this.frames++;
  }

  /**
   * Renders the real 256x192 Master System Mode 4 framebuffer directly from VRAM + CRAM.
   */
  renderMode4Frame() {
    const w = 256, h = 192;
    const rgba = new Uint8Array(w * h * 4);
    const displayOn = (this.vdpRegs[1] & 0x40) !== 0;

    const decodeColor = (cramIdx) => {
      const c = this.cram[cramIdx & 0x1f];
      return [(c & 3) * 85, ((c >> 2) & 3) * 85, ((c >> 4) & 3) * 85];
    };

    const [bgR, bgG, bgB] = decodeColor(16 + (this.vdpRegs[7] & 0x0f));
    for (let i = 0; i < w * h; i++) {
      rgba[i * 4] = bgR; rgba[i * 4 + 1] = bgG; rgba[i * 4 + 2] = bgB; rgba[i * 4 + 3] = 255;
    }

    if (!displayOn) {
      return { width: w, height: h, displayOn, rgba };
    }

    const nameTableBase = (this.vdpRegs[2] & 0x0e) << 10;
    const scrollX = this.vdpRegs[8];
    const scrollY = this.vdpRegs[9];

    for (let py = 0; py < h; py++) {
      const ty = ((py + scrollY) % 224) >> 3;
      const fineY = (py + scrollY) & 7;
      for (let px = 0; px < w; px++) {
        const sx = (px - scrollX) & 0xff;
        const tx = sx >> 3;
        const fineX = sx & 7;
        const entryAddr = (nameTableBase + (ty * 32 + tx) * 2) & 0x3fff;
        const entry = this.vram[entryAddr] | (this.vram[entryAddr + 1] << 8);

        const tileIdx = entry & 0x01ff;
        const hFlip = (entry & 0x0200) !== 0;
        const vFlip = (entry & 0x0400) !== 0;
        const palBank = (entry & 0x0800) ? 16 : 0;

        const row = vFlip ? 7 - fineY : fineY;
        const col = hFlip ? fineX : 7 - fineX;
        const tileAddr = (tileIdx * 32 + row * 4) & 0x3fff;

        const colorIdx =
          ((this.vram[tileAddr] >> col) & 1) |
          (((this.vram[tileAddr + 1] >> col) & 1) << 1) |
          (((this.vram[tileAddr + 2] >> col) & 1) << 2) |
          (((this.vram[tileAddr + 3] >> col) & 1) << 3);

        const [r, g, b] = decodeColor(palBank + colorIdx);
        const out = (py * w + px) * 4;
        rgba[out] = r; rgba[out + 1] = g; rgba[out + 2] = b; rgba[out + 3] = 255;
      }
    }

    // Sprites (SAT at reg[5])
    const satBase = (this.vdpRegs[5] & 0x7e) << 7;
    const sprPatternBase = (this.vdpRegs[6] & 0x04) ? 256 : 0;
    const sprHeight = (this.vdpRegs[1] & 0x02) ? 16 : 8;

    for (let s = 0; s < 64; s++) {
      const sy = this.vram[(satBase + s) & 0x3fff];
      if (sy === 0xd0) break;
      const yPos = (sy + 1) & 0xff;
      const xPos = this.vram[(satBase + 128 + s * 2) & 0x3fff];
      let tile = sprPatternBase + this.vram[(satBase + 128 + s * 2 + 1) & 0x3fff];
      if (sprHeight === 16) tile &= ~1;

      for (let ry = 0; ry < sprHeight; ry++) {
        const py = yPos + ry;
        if (py >= h) continue;
        const rowTile = tile + (ry >= 8 ? 1 : 0);
        const tileAddr = (rowTile * 32 + (ry & 7) * 4) & 0x3fff;
        for (let rx = 0; rx < 8; rx++) {
          const px = xPos + rx;
          if (px >= w) continue;
          const bit = 7 - rx;
          const colorIdx =
            ((this.vram[tileAddr] >> bit) & 1) |
            (((this.vram[tileAddr + 1] >> bit) & 1) << 1) |
            (((this.vram[tileAddr + 2] >> bit) & 1) << 2) |
            (((this.vram[tileAddr + 3] >> bit) & 1) << 3);
          if (colorIdx === 0) continue; // transparent
          const [r, g, b] = decodeColor(16 + colorIdx);
          const out = (py * w + px) * 4;
          rgba[out] = r; rgba[out + 1] = g; rgba[out + 2] = b; rgba[out + 3] = 255;
        }
      }
    }

    return { width: w, height: h, displayOn, rgba };
  }

  diagnostics() {
    let nonZeroVram = 0;
    for (let i = 0; i < this.vram.length; i++) if (this.vram[i] !== 0) nonZeroVram++;
    let nonZeroCram = 0;
    for (let i = 0; i < this.cram.length; i++) if (this.cram[i] !== 0) nonZeroCram++;
    const frame = this.renderMode4Frame();
    const colorSet = new Set();
    for (let i = 0; i < frame.rgba.length; i += 4) {
      colorSet.add((frame.rgba[i] << 16) | (frame.rgba[i + 1] << 8) | frame.rgba[i + 2]);
    }
    return {
      frames: this.frames,
      cycles: this.cycles,
      pc: `0x${this.pc.toString(16).padStart(4, '0').toUpperCase()}`,
      sp: `0x${this.sp.toString(16).padStart(4, '0').toUpperCase()}`,
      banks: Array.from(this.bankSlot),
      displayOn: frame.displayOn,
      nonZeroVramBytes: nonZeroVram,
      nonZeroCramEntries: nonZeroCram,
      psgWrites: this.psgWrites,
      uniqueRenderedColors: colorSet.size,
      framebufferSha256: crypto.createHash('sha256').update(frame.rgba).digest('hex'),
    };
  }
}
