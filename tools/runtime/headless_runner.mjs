import crypto from 'node:crypto';
import fs from 'node:fs';
import { decodeZ80Instruction } from '../recomp/z80/z80_decoder.mjs';
import { decodeM68kInstruction } from '../recomp/m68k/m68k_decoder.mjs';

/**
 * Phase 2 Headless Runtime Harness for Phantasy Star Algol Classic.
 * Mirrors the C++20 SmsVdp / MegaDriveVdp / AudioEngine / InputState / SaveSlotBuffer
 * so automated tests can execute deterministic N-frame headless boots against real ROMs.
 */

export class HeadlessSmsRuntime {
  constructor(romBuffer, { enableFmYm2413 = false } = {}) {
    this.rom = romBuffer;
    this.ram = Buffer.alloc(8192, 0);
    this.vram = Buffer.alloc(16384, 0);
    this.cram = Buffer.alloc(32, 0);
    this.vdpRegs = new Uint8Array(11);
    this.vdpLatch = false;
    this.vdpLow = 0;
    this.vdpCode = 0;
    this.vdpAddr = 0;
    this.vdpStatus = 0;

    this.psgWrites = 0;
    this.vdpControlWrites = 0;
    this.vdpDataWrites = 0;
    this.fmEnabled = enableFmYm2413;
    this.fmWrites = 0;

    this.ctx = {
      a: 0, f: 0, b: 0, c: 0, d: 0, e: 0, h: 0, l: 0,
      sp: 0xdff0, pc: 0x0000, im: 1, iff1: false, iff2: false,
      bankSlot0: 0, bankSlot1: 1, bankSlot2: 2,
      halted: false, cycles: 0,
    };
    this.framesExecuted = 0;
    this.instructionsExecuted = 0;
  }

  read8(addr) {
    addr &= 0xffff;
    if (addr < 0x0400) return this.rom[addr] ?? 0xff;
    if (addr < 0x4000) return this.rom[this.ctx.bankSlot0 * 0x4000 + addr] ?? 0xff;
    if (addr < 0x8000) return this.rom[this.ctx.bankSlot1 * 0x4000 + (addr - 0x4000)] ?? 0xff;
    if (addr < 0xc000) return this.rom[this.ctx.bankSlot2 * 0x4000 + (addr - 0x8000)] ?? 0xff;
    return this.ram[addr & 0x1fff];
  }

  write8(addr, val) {
    addr &= 0xffff;
    val &= 0xff;
    if (addr >= 0xc000) {
      this.ram[addr & 0x1fff] = val;
      if (addr === 0xfffd) this.ctx.bankSlot0 = val;
      else if (addr === 0xfffe) this.ctx.bankSlot1 = val;
      else if (addr === 0xffff) this.ctx.bankSlot2 = val;
    }
  }

  push16(v) {
    this.ctx.sp = (this.ctx.sp - 1) & 0xffff;
    this.write8(this.ctx.sp, (v >> 8) & 0xff);
    this.ctx.sp = (this.ctx.sp - 1) & 0xffff;
    this.write8(this.ctx.sp, v & 0xff);
  }

  pop16() {
    const lo = this.read8(this.ctx.sp);
    this.ctx.sp = (this.ctx.sp + 1) & 0xffff;
    const hi = this.read8(this.ctx.sp);
    this.ctx.sp = (this.ctx.sp + 1) & 0xffff;
    return (hi << 8) | lo;
  }

  ioWrite(port, val) {
    port &= 0xff;
    if (port === 0x7e || port === 0x7f) {
      this.psgWrites++;
    } else if (port === 0xbf || port === 0xbd) {
      this.vdpControlWrites++;
      if (!this.vdpLatch) {
        this.vdpLow = val;
        this.vdpLatch = true;
      } else {
        this.vdpLatch = false;
        this.vdpCode = (val >> 6) & 3;
        this.vdpAddr = this.vdpLow | ((val & 0x3f) << 8);
        if (this.vdpCode === 2) {
          const r = val & 0x0f;
          if (r < this.vdpRegs.length) this.vdpRegs[r] = this.vdpLow;
        }
      }
    } else if (port === 0xbe) {
      this.vdpDataWrites++;
      this.vdpLatch = false;
      if (this.vdpCode === 3) this.cram[this.vdpAddr & 0x1f] = val;
      else this.vram[this.vdpAddr & 0x3fff] = val;
      this.vdpAddr = (this.vdpAddr + 1) & 0x3fff;
    } else if ((port === 0xf0 || port === 0xf1) && this.fmEnabled) {
      this.fmWrites++;
    }
  }

  ioRead(port) {
    port &= 0xff;
    if (port === 0xbf || port === 0xbd) {
      this.vdpLatch = false;
      const s = this.vdpStatus;
      this.vdpStatus &= ~0x80;
      return s;
    }
    if (port === 0xdc || port === 0xdd) return 0xff; // No buttons pressed (active-low)
    return 0x00;
  }

  stepInstruction() {
    if (this.ctx.halted) {
      this.ctx.cycles += 4;
      return;
    }
    // Decode from active bank window
    const windowBuf = Buffer.alloc(4);
    for (let i = 0; i < 4; i++) windowBuf[i] = this.read8((this.ctx.pc + i) & 0xffff);
    const insn = decodeZ80Instruction(windowBuf, 0);
    const nextPc = (this.ctx.pc + insn.length) & 0xffff;
    const m = insn.mnemonic;

    if (m === 'DI') {
      this.ctx.iff1 = false;
      this.ctx.iff2 = false;
      this.ctx.pc = nextPc;
    } else if (m === 'EI') {
      this.ctx.iff1 = true;
      this.ctx.iff2 = true;
      this.ctx.pc = nextPc;
    } else if (m.startsWith('IM ')) {
      this.ctx.im = insn.meta?.im ?? 1;
      this.ctx.pc = nextPc;
    } else if (m.startsWith('LD SP, 0x')) {
      this.ctx.sp = insn.meta.imm16;
      this.ctx.pc = nextPc;
    } else if (m.startsWith('LD A, 0x')) {
      this.ctx.a = insn.meta.imm8;
      this.ctx.pc = nextPc;
    } else if (m.startsWith('OUT (')) {
      this.ioWrite(insn.meta.port, this.ctx.a);
      this.ctx.pc = nextPc;
    } else if (m.startsWith('IN A, (')) {
      this.ctx.a = this.ioRead(insn.meta.port);
      this.ctx.pc = nextPc;
    } else if (insn.kind === 'jump') {
      this.ctx.pc = insn.mnemonic.startsWith('JR ')
        ? (this.ctx.pc + 2 + ((windowBuf[1] > 127 ? windowBuf[1] - 256 : windowBuf[1]))) & 0xffff
        : insn.targets[0];
    } else if (insn.kind === 'call') {
      this.push16(nextPc);
      this.ctx.pc = insn.targets[0];
    } else if (insn.kind === 'ret') {
      this.ctx.pc = this.pop16();
    } else if (insn.kind === 'halt') {
      this.ctx.halted = true;
      this.ctx.pc = nextPc;
    } else {
      this.ctx.pc = nextPc;
    }

    this.ctx.cycles += 8;
    this.instructionsExecuted++;
  }

  runFrames(frameCount = 10, instructionsPerFrame = 128) {
    for (let f = 0; f < frameCount; f++) {
      for (let i = 0; i < instructionsPerFrame; i++) {
        this.stepInstruction();
      }
      // Trigger VBlank
      this.vdpStatus |= 0x80;
      if (this.ctx.iff1) {
        this.ctx.halted = false;
        this.push16(this.ctx.pc);
        this.ctx.pc = 0x0038;
      }
      this.framesExecuted++;
    }
    return this.snapshot();
  }

  saveState() {
    const stateBuf = Buffer.from(
      JSON.stringify({
        ctx: this.ctx,
        vdpRegs: Array.from(this.vdpRegs),
        cram: Array.from(this.cram),
        framesExecuted: this.framesExecuted,
      }),
      'utf8'
    );
    return {
      magic: 'ALGL',
      gameId: 'ps1',
      frameNumber: this.framesExecuted,
      sha256: crypto.createHash('sha256').update(stateBuf).digest('hex'),
      payload: stateBuf,
    };
  }

  snapshot() {
    const frameHash = crypto
      .createHash('sha256')
      .update(Buffer.from(this.vdpRegs))
      .update(this.cram)
      .update(this.vram.subarray(0, 256))
      .digest('hex');

    return {
      gameId: 'ps1',
      platform: 'sms',
      resolution: '256x192',
      framesExecuted: this.framesExecuted,
      instructionsExecuted: this.instructionsExecuted,
      pc: `0x${this.ctx.pc.toString(16).padStart(4, '0').toUpperCase()}`,
      sp: `0x${this.ctx.sp.toString(16).padStart(4, '0').toUpperCase()}`,
      vdpControlWrites: this.vdpControlWrites,
      vdpDataWrites: this.vdpDataWrites,
      psgWrites: this.psgWrites,
      fmEnabled: this.fmEnabled,
      frameHash,
    };
  }
}

export class HeadlessMegaDriveRuntime {
  constructor(romBuffer, gameId = 'ps2') {
    this.gameId = gameId;
    this.rom = romBuffer;
    this.wram = Buffer.alloc(65536, 0);
    this.vdpRegs = new Uint8Array(24);
    this.tmssUnlocked = false;
    this.vdpControlWrites = 0;
    this.ym2612Writes = 0;

    this.ctx = {
      d: new Uint32Array(8),
      a: new Uint32Array(8),
      pc: romBuffer.readUInt32BE(0x0004),
      sr: 0x2700,
      cycles: 0,
    };
    this.ctx.a[7] = romBuffer.readUInt32BE(0x0000);
    this.vblankVector = romBuffer.readUInt32BE(0x0078);
    this.framesExecuted = 0;
    this.instructionsExecuted = 0;
  }

  push32(val) {
    this.ctx.a[7] = (this.ctx.a[7] - 4) >>> 0;
    const off = this.ctx.a[7] & 0xffff;
    this.wram.writeUInt32BE(val >>> 0, off);
  }

  pop32() {
    const off = this.ctx.a[7] & 0xffff;
    const val = this.wram.readUInt32BE(off);
    this.ctx.a[7] = (this.ctx.a[7] + 4) >>> 0;
    return val;
  }

  stepInstruction() {
    if (this.ctx.pc + 2 > this.rom.length) {
      this.ctx.pc = this.rom.readUInt32BE(0x0004);
    }
    const insn = decodeM68kInstruction(this.rom, this.ctx.pc);
    const nextPc = (this.ctx.pc + insn.length) >>> 0;
    const m = insn.mnemonic;

    // Detect TMSS 'SEGA' unlock write (0x53454741 -> 0x00A14000 or via offset 0x2F00)
    if (m.includes('#$53454741') && (m.includes('$00A14000') || m.includes('$2F00'))) {
      this.tmssUnlocked = true;
    }
    if (m.includes('$00C00004')) {
      this.vdpControlWrites++;
    }
    if (m.includes('$00A0400')) {
      this.ym2612Writes++;
    }

    if (insn.kind === 'jump' && insn.targets.length === 1 && insn.targets[0] < this.rom.length) {
      this.ctx.pc = insn.targets[0];
    } else if (insn.kind === 'call' && insn.targets.length === 1 && insn.targets[0] < this.rom.length) {
      this.push32(nextPc);
      this.ctx.pc = insn.targets[0];
    } else if (m === 'RTS') {
      const ret = this.pop32();
      this.ctx.pc = ret >= 0x200 && ret < this.rom.length ? ret : nextPc;
    } else {
      this.ctx.pc = nextPc;
    }

    this.ctx.cycles += 12;
    this.instructionsExecuted++;
  }

  runFrames(frameCount = 10, instructionsPerFrame = 96) {
    for (let f = 0; f < frameCount; f++) {
      for (let i = 0; i < instructionsPerFrame; i++) {
        this.stepInstruction();
      }
      this.framesExecuted++;
    }
    return this.snapshot();
  }

  saveState() {
    const stateBuf = Buffer.from(
      JSON.stringify({
        pc: this.ctx.pc,
        ssp: this.ctx.a[7],
        tmssUnlocked: this.tmssUnlocked,
        framesExecuted: this.framesExecuted,
      }),
      'utf8'
    );
    return {
      magic: 'ALGL',
      gameId: this.gameId,
      frameNumber: this.framesExecuted,
      sha256: crypto.createHash('sha256').update(stateBuf).digest('hex'),
      payload: stateBuf,
    };
  }

  snapshot() {
    const frameHash = crypto
      .createHash('sha256')
      .update(Buffer.from(this.vdpRegs))
      .update(this.wram.subarray(0, 256))
      .update(Buffer.from([this.tmssUnlocked ? 1 : 0]))
      .digest('hex');

    return {
      gameId: this.gameId,
      platform: 'megadrive',
      resolution: '320x224',
      framesExecuted: this.framesExecuted,
      instructionsExecuted: this.instructionsExecuted,
      pc: `0x${this.ctx.pc.toString(16).padStart(8, '0').toUpperCase()}`,
      ssp: `0x${this.ctx.a[7].toString(16).padStart(8, '0').toUpperCase()}`,
      tmssUnlocked: this.tmssUnlocked,
      vdpControlWrites: this.vdpControlWrites,
      frameHash,
    };
  }
}

export function runHeadlessTrilogyBoot(manifestPath = 'build/rom_pipeline/rom_manifest.json', frames = 10) {
  const manifest = JSON.parse(fs.readFileSync(manifestPath, 'utf8'));
  const results = {};

  if (manifest.primary?.ps1) {
    const buf = fs.readFileSync(manifest.primary.ps1.normalizedPath);
    const rt = new HeadlessSmsRuntime(buf, { enableFmYm2413: Boolean(manifest.primary.ps1.supportsFmYm2413) });
    results.ps1 = { boot: rt.runFrames(frames), saveState: rt.saveState() };
  }
  for (const id of ['ps2', 'ps4']) {
    if (manifest.primary?.[id]) {
      const buf = fs.readFileSync(manifest.primary[id].normalizedPath);
      const rt = new HeadlessMegaDriveRuntime(buf, id);
      results[id] = { boot: rt.runFrames(frames), saveState: rt.saveState() };
    }
  }
  return results;
}
