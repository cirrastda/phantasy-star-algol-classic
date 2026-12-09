import { decodeM68kInstruction } from './m68k_decoder.mjs';

/**
 * Motorola 68000 Control Flow Graph (CFG) Analyzer for Mega Drive (PS2 & PS4).
 * Discovers basic blocks starting from ROM vector table entry points (Initial PC, HBlank, VBlank),
 * records call targets and indirect jump/call sites (for dispatch table + interpreter fallback).
 */

export function analyzeM68kCfg(
  romBuffer,
  {
    entryPoints = null,
    maxInstructions = 2500,
  } = {}
) {
  const romLimit = romBuffer.length;
  const initialPc = romBuffer.readUInt32BE(0x0004);
  const hblankIrq = romBuffer.readUInt32BE(0x0070);
  const vblankIrq = romBuffer.readUInt32BE(0x0078);

  const rawEntries = entryPoints ?? [initialPc, vblankIrq, hblankIrq];
  const validEntries = rawEntries.filter((addr) => addr >= 0x200 && addr < romLimit && (addr & 1) === 0);
  const ramEntries = rawEntries.filter((addr) => addr >= 0xff0000);

  const visitedBlockStarts = new Set();
  const blocks = new Map();
  const callTargets = new Set(validEntries);
  const indirectSites = [];
  const queue = [...validEntries];
  let totalInstructions = 0;

  while (queue.length > 0 && totalInstructions < maxInstructions) {
    const startPc = queue.shift();
    if (startPc < 0x200 || startPc >= romLimit || (startPc & 1) !== 0 || visitedBlockStarts.has(startPc)) {
      continue;
    }
    visitedBlockStarts.add(startPc);

    const instructions = [];
    const successors = [];
    let pc = startPc;

    while (pc < romLimit && totalInstructions < maxInstructions) {
      const insn = decodeM68kInstruction(romBuffer, pc);
      instructions.push(insn);
      totalInstructions++;

      const nextPc = pc + insn.length;

      if (insn.kind === 'jump') {
        const target = insn.targets[0];
        successors.push(target);
        if (target >= 0x200 && target < romLimit && (target & 1) === 0 && !visitedBlockStarts.has(target)) {
          queue.push(target);
        }
        break;
      }
      if (insn.kind === 'cond_jump') {
        const target = insn.targets[0];
        successors.push(target, nextPc);
        if (target >= 0x200 && target < romLimit && (target & 1) === 0 && !visitedBlockStarts.has(target)) {
          queue.push(target);
        }
        if (nextPc < romLimit && !visitedBlockStarts.has(nextPc)) {
          queue.push(nextPc);
        }
        break;
      }
      if (insn.kind === 'call') {
        const target = insn.targets[0];
        if (target >= 0x200 && target < romLimit && (target & 1) === 0) {
          callTargets.add(target);
          if (!visitedBlockStarts.has(target)) queue.push(target);
        }
        pc = nextPc;
        continue;
      }
      if (insn.kind === 'indirect_call') {
        indirectSites.push({ pc: insn.pc, kind: insn.kind, mnemonic: insn.mnemonic });
        pc = nextPc;
        continue;
      }
      if (insn.kind === 'indirect_jump') {
        indirectSites.push({ pc: insn.pc, kind: insn.kind, mnemonic: insn.mnemonic });
        break;
      }
      if (insn.kind === 'ret' || insn.kind === 'halt') {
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
    architecture: 'm68k',
    romSizeBytes: romLimit,
    entryPoints: validEntries,
    ramVectorEntries: ramEntries,
    blockCount: blocks.size,
    instructionCount: totalInstructions,
    callTargetCount: callTargets.size,
    indirectSites,
    blocks: Array.from(blocks.values()).sort((a, b) => a.startPc - b.startPc),
  };
}
