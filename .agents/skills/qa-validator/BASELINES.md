# Phantasy Star Algol Classic — QA Baselines

Every QA validation run MUST verify the game against these exact baselines. Any deviation is reported as `FAIL` with measured values and reproduction steps.

---

## 1. Performance & Frame Pacing
- **Target**: **60 FPS** (`< 16.666 ms/frame` average frame time).
- **Scope**: Must hold across **all 7 Graphic Styles** (`Original`, `PS1`, `PS2`, `PS4`, `PS1Remake`, `PS2Remake`, `Classic`), with `Scanlines` and `Sharpen` enabled, in both `4:3` and `16:9`.
- **Failure condition**: Any style exceeding `16.666 ms/frame` in Release build or dropping below 60 FPS under normal gameplay.

## 2. Graphic Styles & Visual Filters
- **7 Required Styles**:
  1. `Original (Default)` — `256×192` (4:3) / `342×192` (16:9), native colors.
  2. `Phantasy Star I (8-bit)` — `256×192` / `342×192`, SMS `ps1` pack.
  3. `Phantasy Star II (16-bit)` — `2×` (`512×384` / `684×384`), Scale2x + `ps2` pack + 16-bit micro-texture (zero blur).
  4. `Phantasy Star IV (16-bit)` — `2×` (`512×384` / `684×384`), Scale2x + `ps4` pack + sprite rim contrast (zero blur).
  5. `PS1 Remake (Generation:1)` — `2×` (`512×384` / `684×384`), Scale2x + `ps1_remake` pack + cel-shaded sprite outline (zero blur).
  6. `PS2 Remake (Generation:2)` — `2×` (`512×384` / `684×384`), Scale2x + `ps2_remake` pack + cel-shaded sprite outline (zero blur).
  7. `Classic (HD-2D)` — `2×` (`512×384` / `684×384`), Scale2x + planetary directional lighting + bloom.
- **Label Rules**:
  - `Classic` MUST be labeled `Classic (HD-2D)` — **must NOT reference external game titles** (e.g., no "Sea of Stars").
  - Both `PS1 Remake (Generation:1)` and `PS2 Remake (Generation:2)` must be present and distinct.
- **Hotkeys**: `F1`–`F6` + `F11` (Classic), `F7` (Scanlines), `F8` (Sharpen), `F9` (4:3 / 16:9), `M` (Show Maps).

## 3. Aspect Ratio, Widescreen & HUD
- **4:3 Mode**:
  - Menu label must be `"4:3"` (must **NOT** say `"SEGA AGES HUD"`).
  - Game viewport anchored LEFT; right sidebar displays **Character Portraits**, `"Level X"`, `HP`, `MP`, `EXP`, `MESETA`, and **Automap** (when `Show Maps = Yes`).
- **16:9 Mode**:
  - **Must NOT stretch `256×192` horizontally.**
  - Renders true `342×192` (`684×384` in 2× HD) by extending Overworld/Town terrain from `0xCC00..0xCFFF` metatile cache (43 px left + 43 px right) or clean 3D dungeon/backdrop extension.
  - When `Show Maps = Yes`, Automap renders as a floating translucent overlay.

## 4. Automap & Overworld Landmarks (PS1)
- **Overworld**: Renders actual terrain colors from `0xCC00..0xCFFF` (ocean blue, Palma forest dark green, plains green, paved road light gray, cave brown/gray) + zoom appropriate to Overworld vs Town.
- **Palma Landmarks (ROM `0xE935` verified)**:
  - Towns: `Camineet (82, 44)`, `Parolit (70, 55)`, `Scion (103, 43)`, `Bortevo (118, 77)`, `Gothic (67, 28)`, `Loar (14, 14)`, `Abion (24, 48)`, `Eppi (85, 76)`, `Spaceport (54, 54)`.
  - Dungeons: `Odin Cave (76, 63)`, `Medusa Twr (22, 35)`, `Medusa Cv (25, 45)`, `Naula Cave (114, 6)`, `North Cave (98, 9)`, `Baya Malay (104, 18)`, `Iala Cave (104, 32)`, `Bortevo Cv (118, 54)`, `Eppi Cave (50, 80)`, `Triada (32, 76)`.
- **3D Dungeons**: Accurate walls/corridors + POIs for chests, NPCs, bosses, traps, and secret passages.

## 5. Audio
- **WaveOut PCM Output**: Active audio during gameplay (non-zero PCM amplitude after boot).
- **Sound Modes**: `Original`, `Always PSG (SN76489)`, `Always FM (YM2413)`.

## 6. Gameplay Multipliers (XP & Mesetas)
- **Allowed Values**: `0.5x`, `1x`, `2x`, `4x` with deterministic `round()` and minimum `1` when `base > 0`.
- **Guards**: Must NOT multiply starting New Game values while `gameMode < 0x08` (Title Screen / Init).
- **Battle Rewards**: `0x2925` Z80 hook scales Mesetas before victory dialog & `AddMesetas` without double-multiplying.

## 7. Save / Load / Autosave & Menus
- **Splash & Navigation**: Splash screen on startup; `ESC` / `START` opens Pause Overlay; "Voltar ao Menu Principal" stops the active game session cleanly.
- **Start Menu**: `Continuar Jogo` only appears when a save exists; `Carregar Jogo` lists Autosave + 20 manual slots without developer explanations.
- **Overwrite Confirmation**: Saving to an already-occupied manual slot MUST prompt `SOBRESCREVER SAVE?` (defaulting to `Não, Cancelar`).
- **Location Accuracy**: `townNameForRam` must report `"Camineet"` in Camineet (not `"Eppi"` or `"Baya Malay"`).
- **Localization**: `pt-BR`, `en-US`, `ja-JP` UI & ROM overlay tables synchronized.

## 8. ROM & Repository Hygiene
- Zero copyrighted ROM bytes tracked in `git`; `.gitignore` blocks `roms/` and `build/`.
- `npm test` (`33/33`) and `ctest` (`2/2`) pass 100%.
