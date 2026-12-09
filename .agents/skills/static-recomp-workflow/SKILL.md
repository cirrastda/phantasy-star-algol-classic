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
4. If MSVC + CMake + Ninja are installed on Windows, configure and build:
   ```powershell
   cmake --preset windows-x64-debug
   cmake --build --preset windows-x64-debug
   ctest --preset windows-x64-debug --output-on-failure
   ```
5. Run `npm test` to confirm all pipeline, vector extraction, and runtime contract tests pass.
