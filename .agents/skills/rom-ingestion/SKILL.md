---
name: rom-ingestion
description: >-
  Use this skill when ingesting, validating, deinterleaving, or troubleshooting
  user-provided Phantasy Star I (SMS), II (MD/SMD), or IV (MD/BIN) ROMs.
---

# ROM Ingestion Workflow

## Purpose
Validates and normalizes user-supplied ROMs from `roms/` into `build/rom_pipeline/` without ever modifying source ROMs or committing copyrighted files to Git.

## Steps

1. Confirm ROM files exist locally in `roms/` (never commit this folder).
2. Run the ingestion CLI:
   ```powershell
   npm run rom:ingest
   ```
3. Inspect `build/rom_pipeline/rom_manifest.json` to verify:
   - **Phantasy Star I** (`.sms`) detected with `TMR SEGA` header and Sega Mapper 512 KiB layout.
   - **Phantasy Star II** (`.smd` or `.bin`) deinterleaved if `.smd` and detected with `SEGA MEGA DRIVE` / `PHANTASY STAR 2` header.
   - **Phantasy Star IV** (`.bin` or `.smd`) detected with `SEGA GENESIS` / `PHANTASY STAR` header.
   - Sidecar files (such as `.gsv`) marked as ignored without errors.
4. Run the automated ROM pipeline tests:
   ```powershell
   npm test
   ```
