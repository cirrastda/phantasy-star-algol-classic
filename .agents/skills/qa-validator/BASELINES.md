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
- **3D Dungeons**: Accurate walls/corridors decoded from `0xCB00..0xCBFF` (`raw & 0x07`: `0`=Floor, `1`=Wall, `2..6`=Door, `7`=Secret; `raw & 0x08`=Event; `raw & 0x80`=Opened), BFS reachability filtering out completely inaccessible walled-off pockets, stylized vector mini-icons per cell, and a 2-row visual icon legend below the map.

## 5. Audio
- **WaveOut PCM Output**: Active audio during gameplay (non-zero PCM amplitude after boot).
- **Sound Modes**: `Original`, `Always PSG (SN76489)`, `Always FM (YM2413)`.
  - `SmsMachine` latches port `0xF2` (`portF2`) so native Japanese/FM-patched ROMs pass the `0x03AE..0x03BF` YM2413 hardware detection loop (`C == 7`).
  - When playing a Western/Brazilian PSG-only PS1 ROM in `Always FM`, the runtime mirrors `0xC004` music/SFX commands into the optional Japanese YM2413 FM Co-Processor (Bank `0x0C` `0x8000`/`0x8052`, when `Phantasy_Star_(Japan).sms` is present locally) for authentic YM2413 FM audio, and falls back to 2-operator PSG→FM synthesis otherwise (never silently reverting to raw PSG).
  - On Mega Drive (PS2 / PS4), `Original` and `Always FM` both preserve the full native soundtrack (`YM2612 FM + SN76489 PSG`), while `Always PSG` plays the **complete soundtrack in an 8-bit PSG demake mode** (`Ym2612Fm::stepSamplePsgDemake`: all 6 YM2612 channels synthesized as SN76489-style 50% square waves + LFSR noise for DAC drums, mixed with native PSG).
- **Menu Soundtrack**: `assets/musics/storming_the_glass_fortress.mp3` loops via `Win32MenuBgmPlayer` on `SplashScreen`, `MainMenu`, `OptionsMenu`, `GameStartMenu`, and `SaveSlotMenu` (when opened from MainMenu), and stops immediately upon entering gameplay (`PlayingGame` / `TransitionScreen`).

## 6. Gameplay Multipliers (XP & Mesetas)
- **Allowed Values**: `0.5x`, `1x`, `2x`, `4x` with deterministic `round()` and minimum `1` when `base > 0`.
- **Guards**: Must NOT multiply starting New Game values while `gameMode < 0x08` (Title Screen / Init).
- **Battle Rewards**: `0x2925` Z80 hook scales Mesetas before victory dialog & `AddMesetas` without double-multiplying.
- **XP Ordering**: in all three games the scaled reward must feed the victory text, party XP addition, and level-up threshold. PS1 hooks `0xC2D0` before `0x170D`/`0x1770` (re-armed at `0x60D3`); PS2 hooks post-division per-character `D0` at `0x00F2CC` (before `$DE6A` dialog write and `0x00F2E8` `ADD.L`, avoiding `DIVU.W` overflow and `+1` drift); PS4 hooks post-division per-character `D1` at `0x003042`. A post-frame fallback is disabled for the whole ROM when its instruction signature is available.
- **Level Progression Playtest**: verify displayed victory XP matches the scaled XP (`ps1MsgNum` in PS1, `ps2MsgNum` in PS2, hook telemetry in PS4), stop attacking as soon as XP changes, dismiss only reward text until returning to the Overworld, and fail if the route enters a native save/name screen. PS1 `4x` must reach `Lv2` (Alis), PS2 `4x` must reach `Lv2` (Nei), and PS4 `4x` must reach `Lv2` (Chaz) in real battle progression.
- **PS1 Guard (implemented)**: the live scaler ignores gains while `gameMode < 0x08 && savedGameMode < 0x08` (title/intro/init). Battle modes (e.g. `0x04` with saved `0x0B`) DO scale. PS1 New Game starts with `0` Mesetas (the `50` belongs to the first dungeon chest).
- **TODO (not implemented)**: Option `Aplicar Multiplicador de Mesetas: Somente em batalhas / Qualquer Meseta ganha` (default `Somente em batalhas`) + A/B `1x` vs `4x` battle tests. Full spec: `docs/todo-meseta-multiplier-mode.md`. Today's behavior is effectively `Qualquer Meseta ganha` (a non-battle `+100` became `+400` in the PS4 playtest).

## 7. Save / Load / Autosave & Menus
- **Producer Logos & Splash**: Producer logos sequence (`assets/logos/cirrastec.png` -> `canaldodudu.png` -> `cirrasretrogames.png`) on `#000000` plays before the title Splash screen on startup; `ESC` (keyboard) and `Select / Share / Back` (joystick `OpenMenu`) open/close the Algol Pause/Options Overlay across all 3 games, while `Start` maps natively to **Master System PAUSE (NMI `0x0066`)** in PS1 and **Mega Drive Start** in PS2/PS4; "Voltar ao Menu Principal" stops the active game session cleanly.
- **Start Menu**: `Continuar Jogo` only appears when a save exists for the active game (`PS1`/`PS2`/`PS4`); `Carregar Jogo` lists Autosave + 20 manual slots independently per game.
- **Overwrite Confirmation**: Saving to an already-occupied manual slot MUST prompt `SOBRESCREVER SAVE?` (defaulting to `Não, Cancelar`).
- **Location Accuracy**: `townNameForRam` and `planetForRam` must use ROM-verified `kLocationId` (`0xC309`, table `0x0DC1`/`0xE935`) as primary source of truth: `"Camineet"` on `"Palma"` (`82, 44`), Motavia Spaceport (`0x10`) / Paseo (`0x0E`) on `"Motavia"` (`100, 32`) — never misreporting Motavia as `"Eppi - Palma"` — and Aukba (`0x13`) / Skure (`0x14`) on `"Dezoris"`.
- **Localization**: `pt-BR`, `en-US`, `ja-JP` UI & ROM overlay tables synchronized.

## 8. Phantasy Star II & Phantasy Star IV (Mega Drive Static Recomp)
- **ROM Ingestion & Recomp**: `ps2_pt_br.bin` (and regional variants) and `ps4_pt_br.bin` load cleanly into `MdMachine` (Motorola 68000 + YM7101 VDP + YM2612 OPN2 FM + SN76489 PSG).
- **Boot, Rendering & 60 FPS**: Both PS2 and PS4 boot to real non-black rendered Mega Drive graphics (`320×224` H40 in 4:3) at `< 16.666 ms/frame` with active PCM audio (`max_pcm > 0`).
- **True 16:9 Widescreen**: Both PS2 and PS4 render unstretched `398×224` widescreen in 16:9 mode with floating translucent Automap when `Show Maps = Yes`.
- **All Non-Style Options Applied**: `Scanlines`, `Sharpen`, `4:3` (with right sidebar HUD) / `16:9`, `Show Maps`, `XP Multiplier` & `Meseta Multiplier` (`0.5x`..`4x`, guarded with `wasGameplayActive_` > 60f warmup so New Game starting Mesetas `200`/`500` and Alys's initial `2457` EXP are never multiplied), `Language`, `Sound Mode`, `Pause Menu`, per-game `Save/Load Slots` + `Overwrite Confirm` + `Autosave`, and `Gamepad + Keyboard` (`Select/Share` opens Algol Menu; `Start` passes through to Mega Drive Start / SMS PAUSE NMI `0x0066`).
- **Per-Character Sidebar HUD Portraits**: Every playable character in PS1 (4), PS2 (8), and PS4 (11) loads `assets/portrait_<name>.jpg` via dynamic lookup and NEVER falls back to Alis's portrait.
- **Real End-to-End Playtest & Full 4× Battles**:
  - **PS2**: Must enter Paseo (`Meseta=200`, `EXP=0`), recruit **Nei** (both Rolf & Nei cards live on sidebar HUD), exit Paseo East Gate to Motavia Overworld, fight a real battle to **full victory**, and verify live `4×` XP & `4×` Meseta deltas (`dXp >= 12`, `dM >= 20`).
  - **PS4**: Must enter Piata Academy (`Meseta=500`, `Alys EXP=2457`), speak with the Principal, recruit **Hahn** (all 3 cards **Alys + Chaz + Hahn** live on sidebar HUD), descend into the Academy Basement, fight a real battle to **full victory**, and verify live `4×` XP & `4×` Meseta deltas (`dXp >= 20`, `dM >= 16`).
- **Graphic Styles Deferred**: PS2 & PS4 currently render with `Original` graphic style while preserving `Scanlines` and `Sharpen` filters until MD graphic style packs are implemented.

## 9. ROM & Repository Hygiene
- Zero copyrighted ROM bytes tracked in `git`; `.gitignore` blocks `roms/` and `build/`.
- `npm test` (`33/33`) and `ctest` (`2/2`, including Mega Drive M68K/VDP/YM2612/Save/Multiplier unit tests) pass 100%.
