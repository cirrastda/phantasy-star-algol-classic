---
description: Rules for Graphic Styles, Filters, Sega Ages 4:3/16:9 HUD & Automap, Multipliers, and Classic Mode Transitions
---

# Rule: Visuals, HUD, Multipliers & Classic Mode

1. **Seven Mandatory Graphic Styles (Visibly Distinct, Zero Blur & 60-FPS Budget)**
   - `original` (`F1`, default): Native `256×192` (`342×192` in 16:9) visual presentation of each game.
   - `ps1` (`F2`): Master System 8-bit 64-color RGB222 palette from `ps1/pack.bin`.
   - `ps2` (`F3`): Early Mega Drive 16-bit RGB333 palette (`ps2/pack.bin` extracted from PS2 ROM) + **2× Scale2x (`512×384` / `684×384`)** + 16-bit 2×2 micro-texture (zero blur).
   - `ps4` (`F4`): Late Mega Drive 16-bit RGB333 palette (`ps4/pack.bin` extracted from PS4 ROM) + **2× Scale2x (`512×384` / `684×384`)** + crisp sprite rim contrast (zero blur).
   - `ps1_remake` (`F5`): *Sega Ages 2500 Generation:1* inspired (`ps1_remake/pack.bin` from Gen:1 ISO) + **2× Scale2x (`512×384` / `684×384`)** + cel-shaded sprite outline (NEVER box blur).
   - `ps2_remake` (`F6`): *Sega Ages 2500 Generation:2* inspired (`ps2_remake/pack.bin` from Gen:2 ISO) + **2× Scale2x (`512×384` / `684×384`)** + cel-shaded sprite outline (NEVER box blur).
   - `classic` (`F11`): Modern **Classic (HD-2D)** (label MUST NOT reference external game names) — **2× Scale2x (`512×384` / `684×384`)** + pixel-locked planetary directional sunlight, deep teal shadows & emissive bloom (`Palma`, `Motavia`, `Dezoris`).
   - **Performance Mandate**: Hot-path CPU rendering MUST use integer/fixed-point arithmetic and `thread_local` scratch buffers (NEVER `std::pow`, `std::sqrt`, `std::floor`, `std::round`, or per-frame heap copies) to guarantee locked **60 FPS** (`< 16.666 ms/frame`).

2. **Independent Post-Processing Filters & Sound Mode**
   - `scanlines`: Configurable CRT scanline overlay (Off / Subtle / Classic / Strong).
   - `sharpen`: Edge-preserving pixel sharpen (integer 4-neighbor unsharp mask).
   - `soundMode`: Selectable in Options/Pause menu — **Original** (`Original`), **Always PSG** (`AlwaysPsg` / SN76489), or **Always FM** (`AlwaysFm` / YM2413 / YM2612).

3. **Display Aspect Ratio, Modern Cosmic-RPG HUD & Context-Aware Automap**
   - **4:3 Mode** (menu label MUST be `"4:3"`, never `"4:3 (SEGA AGES HUD)"`):
     - Game viewport is anchored to the **LEFT** side of the 16:9 window.
     - The **RIGHT** sidebar uses modern cosmic-blue RPG cards (anti-aliased GDI+/GPU rendering — NEVER flat 90s Win95 boxes) displaying:
       - **Character Portrait Photo** (`assets/portrait_<name>.jpg`), Name, explicit **`Level X`**, gradient HP/MP bars, **`EXP`**, and a **MESETA** badge.
       - **Context-Aware Map** (when `showMaps == true`):
         - **3D Dungeon**: Automatically switches to the **16×16 Dungeon Automap** (`B<n>F`) with walls, corridors, chests, NPCs, bosses, traps, and secret passages.
         - **Town**: Uses `townNameForRam` (`kSavedOverworldX/Y` + `kLocationId 0xC309`, NOT raw tileset index `0xC308`) so Camineet/interiors never misreport as Eppi/Baya Malay.
         - **Overworld**: Renders real live terrain tiles (`0xCC00..0xCFFF`) with exact ROM `0xE935` landmarks (`Odin Cave (76,63)`, `Triada (32,76)`, etc.).
   - **16:9 Mode (True Unstretched Widescreen)**:
     - **NEVER stretch `256×192` horizontally.** Render native `342×192` (`684×384` in 2× HD) via `SmsMode4Renderer::renderWidescreen` using `0xCC00..0xCFFF` metatile cache (+43 px left & +43 px right).
     - When `showMaps == true`, render the context-aware map as a **floating translucent overlay** in the top-right corner.
   - **Save & Overwrite Gate**: 1 Autosave slot + 20 manual slots; saving over an occupied slot MUST prompt `ConfirmOverwriteSave` (`Não, Cancelar` default).
   - **Input & Pause Menu**: Never consume `VK_ESCAPE` twice in the same frame; wire both `ESC` and controller `Start` to `PauseMenu`, and support Xbox/XInput + DirectInput/WinMM (`joyGetPosEx`) controllers.

4. **XP & Meseta Multipliers**
   - Supported values: `0.5`, `1.0` (default), `2.0`, `4.0`.
   - Formula: if `base <= 0` return `0`; otherwise `max(1, round(base * multiplier))`.
   - Guard against `gameMode < 0x08` (Title Screen / New Game init), and pre-scale PS1 battle Mesetas at `0x2925` (`0xC2DD`) without double-multiplying.
   - XP MUST be multiplied before the ROM uses the reward for victory text, party XP writes, and level threshold checks: PS1 `0xC2D0` (`0x170D`/`0x1770`, re-armed at `0x60D3`), PS2 post-division per-character `D0` at `0x00F2CC` (before `$DE6A` message write & `0x00F2E8` `ADD.L`), PS4 post-division per-character `D1` at `0x003042`. A post-frame RAM delta may only be a fallback and MUST be suppressed for every ROM where the instruction signature is available.
   - QA level progression must stop at the first XP increase, return to overworld, and never enter a native save/name menu as evidence of battle completion.

5. **Classic Mode & Editable Transitions**
   - Sequence: `[00_intro_algol]` → **PS1** → `01_ps1_to_ps2` → **PS2** → `02_ps2_to_ps4` → **PS4** → `03_epilogue_algol`.
   - Every transition MUST live in its own file under `transitions/` with structured slides, text transition effects (`fade`, `typewriter`, `starfield_scroll`, `crossfade`), timing, and localized text keys (`pt-BR`, `en-US`, `ja-JP`).

6. **Real-Time Tile, Architecture & Sprite Asset Replacement (`ALTX` + Style Sprites + ROM Extraction) — Mandatory Across All 3 Games**
   - In `Original` mode (or when the selected style matches the active game's own native console, e.g. PS1 in `PS1`, PS2 in `PS2`, PS4 in `PS4`), keep native tile/sprite geometry untouched.
   - For any cross-style rendering (`PS1` applied to PS2/PS4, `PS2`, `PS4`, `Generation:1` (`PS1Remake`), `Generation:2` (`PS2Remake`), and `Classic` (`HD-2D`)):
     - **Extract Real Reference Tiles & Palettes First**: Use `tools/rom_pipeline/md_tile_extractor.mjs` (Nemesis/Kosinski) and `style_pack_extractor.mjs` to extract authentic tile sheets and palettes from `ps2_pt_br.bin`, `ps4_pt_br.bin`, and `Generation:1/2` `.DAT` archives into `build/style_packs/`.
     - **Differentiate Every Structure & Biome Category** with dedicated `2×` sprite assets (`assets/style_buildings/<style>_*.rgba`, `64×64` for `4×4` buildings, `32×32` for `2×2` trees) — NEVER hand-coded flat C++ rectangles and NEVER mere color filters over PS1:
       - **City Houses vs Village Houses vs Destroyed/Ruined Houses**
       - **Shops (`SHOP`), Hospitals / Churches / Sanctuaries (Domes), Spaceports, `EXIT` Arches**
       - **Trees, Bushes, Grass/Turf, Water & Sand/Coastlines (all with per-style 64×64 seamless world-space texture: PS2 dark-dithered turf/caustic cobalt water/cracked amber dirt, PS4 blade tufts/slate-navy water/speckled sand, Gen:1/2 painterly grass/teal-emerald water/brushed sand, Classic HD-2D sunlit blades/rippling water/sand), Cobblestone/Tech Streets, City Walls, Caves, Towers, and 3D Dungeons**
       - **Characters & NPCs** (Alis, party members, town guards, villagers) harmonized with the active style's outlines and palette.
     - **Zero Tile Leaks**: Validate `Mat::Masonry` with >= 2 nametable neighbors (`masonryValid`) while preserving dark outlines on `EXIT`/arches; include the `ty - 1` top dome-cap row in `4×4` house/dome footprints; preserve tree trunks (`cntWarm <= 18` in `Mat::Foliage`); and style `16:9` side margins (`sidePad > 0`).
   - **Bidirectional Style Support**: Playing PS2 or PS4 in `PS1` style (or PS1 in `PS2`/`PS4`/`Gen:1`/`Gen:2`/`Classic` style) MUST also re-tile/re-palette into authentic target-era tiles, proportions, and palettes (never just a color filter).
   - **MUST use live-CRAM palette indexing (`flags & 0x04`)** or `fade256` scaling so fade-in/fade-out, BG palette-select bits (`0x0800` in SMS; palette line 0..3 in MD), and sprite transparency stay 100% accurate, and **skip HUD/font tiles** (`Mat::UiText`) so text stays razor-sharp.
   - **Win32 Audio Output (`Win32AudioOut`)**: Always set `WHDR_DONE` **after** `waveOutPrepareHeader` (which resets `dwFlags` to `WHDR_PREPARED`) and verify `submittedCount() > 0` in `--qa-audit`.
   - **NEVER commit raw ROM tile bytes** in `tools/` or `src/`; generate `tiles.bin` into `build/style_packs/` locally and keep original style sprites in `assets/style_buildings/`.
