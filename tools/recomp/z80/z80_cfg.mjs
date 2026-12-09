import { decodeZ80Instruction } from './z80_decoder.mjs';

/**
 * Z80 Control Flow Graph (CFG) Analyzer for Sega Master System (Sega Mapper, 16 KiB banks).
 * Performs recursive traversal from entry vectors (Reset 0x0000, IRQ 0x0038, NMI 0x0066)
 * across the fixed/initial ROM window (0x0000..0xBFFF), discovering basic blocks,
 * call targets, indirect jump sites, and Sega Mapper bank-switch writes (0xFFFC..0xFFFF).
 */

export function analyzeZ80Cfg(
  romBuffer,
  {
    entryPoints = [0x0000, 0x0038, 0x0066],
    maxInstructions = 2000,
    romAddressLimit = 0xc000,
  } = {}
) {
  const effectiveLimit = Math.min(romBuffer.length, romAddressLimit);
  const visitedBlockStarts = new Set();
  const blocks = new Map(); // startPc -> { startPc, endPc, instructions, successors, isCallTarget }
  const callTargets = new Set(entryPoints);
  const indirectJumpSites = [];
  const mapperWrites = [];
  const queue = [...entryPoints];
  let totalInstructions = 0;

  while (queue.length > 0 && totalInstructions < maxInstructions) {
    const startPc = queue.shift();
    if (startPc < 0 || startPc >= effectiveLimit || visitedBlockStarts.has(startPc)) {
      continue;
    }
    visitedBlockStarts.add(startPc);

    const instructions = [];
    const successors = [];
    let pc = startPc;

    while (pc < effectiveLimit && totalInstructions < maxInstructions) {
      const insn = decodeZ80Instruction(romBuffer, pc);
      instructions.push(insn);
      totalInstructions++;

      // Detect Sega Mapper control writes (0xFFFC..0xFFFF)
      if (insn.meta?.imm16 >= 0xfffc && insn.meta?.imm16 <= 0xffff) {
        mapperWrites.push({ pc: insn.pc, register: insn.meta.imm16, mnemonic: insn.mnemonic });
      }

      const nextPc = pc + insn.length;

      if (insn.kind === 'jump') {
        const target = insn.targets[0];
        successors.push(target);
        if (target < effectiveLimit && !visitedBlockStarts.has(target)) queue.push(target);
        break;
      }
      if (insn.kind === 'cond_jump') {
        const target = insn.targets[0];
        successors.push(target, nextPc);
        if (target < effectiveLimit && !visitedBlockStarts.has(target)) queue.push(target);
        if (nextPc < effectiveLimit && !visitedBlockStarts.has(nextPc)) queue.push(nextPc);
        break;
      }
      if (insn.kind === 'call' || insn.kind === 'cond_call') {
        const target = insn.targets[0];
        callTargets.add(target);
        if (target < effectiveLimit && !visitedBlockStarts.has(target)) queue.push(target);
        // Calls return to nextPc, continue basic block or split cleanly
        pc = nextPc;
        continue;
      }
      if (insn.kind === 'ret' || insn.kind === 'halt') {
        break;
      }
      if (insn.kind === 'indirect_jump') {
        indirectJumpSites.push({ pc: insn.pc, mnemonic: insn.mnemonic });
        break;
      }

      pc = nextPc;
      if (visitedBlockStarts.has(pc)) {
        successors.push(pc);
        break;
      }
    }

    const lastInsn = instructions[instructions.length - 1];
    blocks.set(startPc, {
      startPc,
      endPc: lastInsn ? lastInsn.pc + lastInsn.length : startPc,
      instructions,
      successors,
      isEntryOrCall: callTargets.has(startPc),
    });
  }

  return {
    architecture: 'z80',
    bankCount16KiB: Math.floor(romBuffer.length / 16384),
    entryPoints,
    blockCount: blocks.size,
    instructionCount: totalInstructions,
    callTargetCount: callTargets.size,
    indirectJumpSites,
    mapperWrites,
    blocks: Array.from(blocks.values()).sort((a, b) => a.startPc - b.startPc),
  };
}
