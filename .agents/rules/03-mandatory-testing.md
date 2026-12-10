---
description: Mandatory automated testing policy across every stage of Phantasy Star Algol Classic
---

# Rule: Mandatory Automated Testing at Every Stage

Automated testing is **mandatory and non-negotiable** in this project. No feature, refactor, or pipeline change is complete until its automated tests are written and passing.

## Required Test Coverage by Stage

1. **Stage 1 — ROM Ingestion & Normalization (`tests/rom_pipeline.test.mjs`)**
   - Synthetic unit fixtures for `.sms`, `.smd` (interleaved), `.bin` (raw MD), and non-ROM sidecars (`.gsv`).
   - Real ROM validation tests (automatically executed when `roms/` is populated locally, gracefully skipped in ROM-less CI).
   - Deterministic SHA-256 and deinterleave round-trip verification.

2. **Stage 2 — Static Recompilation & Codegen (`tests/recomp_vectors.test.mjs`)**
   - Z80 reset/NMI/IRQ vector extraction and bank table verification.
   - Motorola 68000 initial SSP/PC vector extraction (big-endian) and entry point validation.
   - Deterministic C++ stub generation & syntax sanity checks.

3. **Stage 3 — Core Systems, Multipliers, HUD & i18n (`tests/game_config_and_multipliers.test.mjs`)**
   - XP & Meseta multiplier math (`0.5x`, `1x`, `2x`, `4x`) including rounding edge cases (`1 * 0.5 -> 1`, `3 * 0.5 -> 2`, `0 * 4 -> 0`).
   - 4:3 left-anchored viewport + right sidebar rect geometry and 16:9 translucent floating map overlay geometry.
   - Validation of all 6 graphic styles, Scanlines/Sharpen toggles, and `pt-BR`/`en-US`/`ja-JP` locale completeness.

4. **Stage 4 — Classic Mode Transitions (`tests/transitions.test.mjs`)**
   - Schema validation of every file in `transitions/*.json`.
   - Verification of transition effect types, slide ordering, and non-empty localized keys.

5. **Stage 5 — Native C++20 Runtime & Headless Execution (`tests/cpp/` via CTest)**
   - Unit tests for C++ settings, multiplier math, HUD layout calculator, Z80/M68K CPU context ops, 60-FPS enforcement across all 7 styles, and `342×192` / `684×384` widescreen.
6. **Stage 6 — QA Validator Baseline Audit (`qa:validate`)**
   - Run `node tools/qa/run_qa_validator.mjs` (`PhantasyStarAlgolClassic.exe --qa-audit` + `ctest` + `npm test`) against `.agents/skills/qa-validator/BASELINES.md` and present the report for user approval.

## Documentation Sync & Verification Gate
- **Mandatory Documentation Sync**: Every feature, bugfix, or UX/baseline change MUST also update the corresponding agentic rules (`.agents/rules/`), QA baselines (`.agents/skills/qa-validator/BASELINES.md`), `AGENTS.md`, and `docs/` in the same task so past regressions never repeat.
- Before finishing any task, agents MUST run `npm test` (and `ctest` when C++ sources are built) and report exact pass/fail counts.
