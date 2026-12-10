---
name: static-recomp-workflow
description: >-
  Use this skill when extending the Z80 (Master System) or Motorola 68000 (Mega Drive)
  static recompiler, adding runtime hooks, or building the native Windows C++20 executable.
---

# Static Recompilation & Native Build Workflow

## Steps

1. Ensure ROMs are ingested first (`npm run rom:ingest`) so `build/rom_pipeline/rom_manifest.json` and normalized ROM binaries exist.
2. Generate or update the static recompilation C++ output:
   ```powershell
   npm run recomp:stub
   ```
3. Verify generated files under `build/generated_recomp/` (Z80 PS1 module, M68K PS2 module, M68K PS4 module).
4. If MSVC + CMake + Ninja are installed on Windows, prefer running via **`mise run cpp:test`** / **`mise run cpp:run`** or VS Code **`F5`** (`Launch PhantasyStarAlgolClassic.exe (C++20 Native Window)`). Close any open `PhantasyStarAlgolClassic.exe` window before relinking to avoid `LNK1104`.
5. When wiring RAM hooks for a new title (PS2 / PS4), always verify:
   - **Active loop state vs 1-frame loader state** (e.g. PS1 uses `0x0A` for dungeon init and `0x0B` for the active dungeon loop, plus `0xC316` during battles/menus).
   - **Saved Overworld coordinates vs local Town scroll** so planet position stays accurate inside towns and dungeons.
   - **Live terrain chunks in RAM** for zoomed Town/Overworld minimap rendering.
6. Run `npm test` and `ctest` to confirm all pipeline, vector extraction, and runtime contract tests pass.
7. **For PS2 & PS4 (Mega Drive YM7101 VDP) Style Asset Packs**:
   - Mirror the PS1 `ALTX` + dynamic VRAM `TileAsset16` cache architecture in `src/graphics/` and `tools/rom_pipeline/style_pack_extractor.mjs`: hash 32-byte 4bpp tiles (`TileAssetPack::hashSmsTile32`), resolve live CRAM palette lines (`0..3`) via `flags & 0x04` so fades and sprite transparency stay intact, and cache unseen VRAM tiles in C++ per `(GraphicStyle, patternHash)` to maintain locked **60 FPS** (`< 16.666 ms/frame`).
