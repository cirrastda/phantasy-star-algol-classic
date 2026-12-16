---
description: Master agentic handbook for Phantasy Star Algol Classic (PC Static Recompilation for Windows)
---

# AGENTS.md — Phantasy Star Algol Classic

Welcome, agent. This repository is **Phantasy Star Algol Classic**, a **PC Static Recompilation (PC Recomp)** project targeting **Windows** that ingests user-supplied ROMs for the classic Algol trilogy:

1. **Phantasy Star I** — Sega Master System (Z80 CPU, TMS9918/SMS VDP, SN76489 PSG + optional YM2413 FM)
2. **Phantasy Star II** — Sega Mega Drive / Genesis (Motorola 68000 + Z80 audio, YM7101 VDP, YM2612 + SN76489)
3. **Phantasy Star IV: The End of the Millennium** — Sega Mega Drive / Genesis (Motorola 68000 + Z80 audio, YM7101 VDP, YM2612 + SN76489)

Just like modern PC Recomp projects (e.g., *N64Recomp*, *Zelda 64: Recompiled*, *GenesisRecomp*), **this repository contains zero copyrighted ROM bytes or extracted game assets**. The user provides their own ROMs locally in `roms/` (gitignored), and the project pipeline validates, normalizes, statically recompiles, and builds a native Windows executable.

---

## Core Product Requirements (Non-Negotiable)

| Pillar | Specification | Reference Doc |
| :--- | :--- | :--- |
| **Game Modes** | Main menu allows playing **PS1**, **PS2**, or **PS4** individually, OR **Classic Mode** (sequential trilogy PS1 → Transition 1 → PS2 → Transition 2 → PS4 → Epilogue). | `docs/classic-mode.md` |
| **Story Transitions** | Dedicated editable file per transition in `transitions/` with animated text transition effects (fade, typewriter, starfield scroll, crossfade) and i18n keys. | `transitions/`, `docs/classic-mode.md` |
| **Graphic Styles** | Runtime-selectable visual styles: **Original** (default, native per game), **PS1** (8-bit SMS palette/tiles), **PS2** (early 16-bit MD, 2× Scale2x), **PS4** (late 16-bit MD, 2× Scale2x), **PS1 Remake** (*Generation:1*, 2× Scale2x), **PS2 Remake** (*Generation:2*, 2× Scale2x), and **Classic** (modern **Classic (HD-2D)** pixel-locked directional lighting, bloom, atmospheric color grading — no external game names in UI). | `docs/visual-styles-and-shaders.md` |
| **Visual Filters** | Independently toggleable **Scanlines** (CRT) and **Sharpen** (crisp pixel-edge enhancement). | `docs/visual-styles-and-shaders.md` |
| **Gameplay Multipliers** | **XP Multiplier** and **Meseta Multiplier**: `0.5x`, `1x` (default), `2x`, `4x` with deterministic rounding (`round`, minimum `1` when base > 0), guarded against `gameMode < 0x08`. | `docs/gameplay-modifiers-and-i18n.md` |
| **Aspect Ratio & HUD** | **4:3** (menu label `"4:3"`, game viewport anchored LEFT, right panel with portraits, Level, HP, MP, EXP, Meseta, and Automap) or **16:9** (true unstretched `342×192` / `684×384` widescreen extending Offscreen Overworld/Town metatiles, never horizontally stretched). | `docs/display-and-hud.md` |
| **Automap Overlay** | **Show Maps: Yes / No**. In `4:3`, rendered in the right sidebar cutout. In `16:9` (Full Screen), rendered as a **floating translucent overlay** in a screen corner. | `docs/display-and-hud.md` |
| **Localization** | **Language: Português (pt-BR), English (en-US), 日本語 (ja-JP)** — applied as a non-destructive translation overlay over whichever regional ROM the user provides. | `docs/gameplay-modifiers-and-i18n.md` |
| **Automated Testing** | **Mandatory at every stage**: ROM ingestion, deinterleaving, static recompilation IR/codegen, runtime systems, HUD/layout math, multipliers, transitions, i18n, and Windows build/headless execution. XP tests must prove scaled reward text, XP totals, and level-up from real battle flow without entering save/name menus. | `docs/testing-strategy.md` |

---

## Repository Map

- `.agents/rules/` — Always-on engineering rules (ROM legality, visual/UX specs, mandatory testing).
- `.agents/skills/` — Actionable workflows (`rom-ingestion`, `static-recomp-workflow`, `quality-gate`).
- `docs/` — Complete architectural and product design documentation.
- `roms/` — **Gitignored** local folder where the user places their ROMs.
- `transitions/` — One JSON file per Classic Mode story transition (`00_intro_algol.json` .. `03_epilogue_algol.json`).
- `config/` — Default user settings schema (`default_settings.json`).
- `locales/` — UI & ROM translation overlay tables (`pt-BR.json`, `en-US.json`, `ja-JP.json`).
- `tools/rom_pipeline/` — ROM detection, `.smd` deinterleaving, header/checksum validation, manifest generation.
- `tools/recomp/` — Static recompiler CLI & Z80 / Motorola 68000 vector/IR/C++ stub generators.
- `src/` — Native Windows C++20 runtime, launcher, graphics styles, HUD/automap, and game hooks.
- `shaders/` — GPU shaders for Classic (*Sea of Stars*-inspired), Scanlines, Sharpen, and palette/style remapping.
- `tests/` — Automated test suites (Node.js pipeline/unit/integration tests + C++ CTest suite).

---

## Standard Agent Commands

```powershell
# 1. Run all automated tests (MUST pass before concluding any task)
npm test

# 2. Ingest, deinterleave, and validate ROMs in roms/
npm run rom:ingest

# 3. Generate static recompilation C++ stubs from the ROM manifest
npm run recomp:stub

# 4. Launch the interactive ROM Setup, Rebuild & Preview UI (http://127.0.0.1:4173)
npm run launcher

# 5. Full verification (tests + ROM pipeline + static recomp)
npm run verify:all

# 6. Run QA Validator against all project baselines (requires user approval gate)
npm run qa:validate
```

When MSVC + CMake + Ninja are available on Windows:
```powershell
cmake --preset windows-x64-debug
cmake --build --preset windows-x64-debug
ctest --preset windows-x64-debug --output-on-failure
```

---

## Golden Rules for Agents

1. **Never commit ROMs or copyrighted assets.** Always check `git status` before committing.
2. **Never break existing tests.** Every new feature, bugfix, or recomp stage MUST include automated tests.
3. **Accept regional & fan-translated ROMs.** Identify titles by SMS (`TMR SEGA`) and Mega Drive (`SEGA MEGA DRIVE` / `SEGA GENESIS`) headers + product codes + optional hash registry—never hard-reject a ROM solely because it is a JP/BR/translated variant.
4. **Always deinterleave `.smd` ROMs** (512-byte header + 16 KiB interleaved blocks) into normalized big-endian `.bin` before recompilation.
5. **Keep transition texts decoupled** in `transitions/*.json` so writers can edit narrative text without touching code.
6. **Sync agentic & project docs on every change.** Whenever you fix a bug, adjust a baseline, or add a feature, update `.agents/rules/`, `.agents/skills/qa-validator/BASELINES.md`, `AGENTS.md`, and `docs/` in the same task so past regressions never repeat.
