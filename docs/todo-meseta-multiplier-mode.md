# TODO — Meseta Multiplier Scope Option ("Aplicar Multiplicador de Mesetas")

**Status:** NOT IMPLEMENTED (specification only). Requested by the project owner on 2026-12-11.
**Origin:** QA review of the XP/Meseta multiplier tests (see "Evidence" below).
**Rule:** per `AGENTS.md` Golden Rule 6, the implementer MUST update `.agents/rules/`, `.agents/skills/qa-validator/BASELINES.md`, `AGENTS.md` and `docs/` in the same task.

---

## 1. Goal (owner's words, translated)

Add a menu option **"Aplicar Multiplicador de Mesetas"** with exactly two values:

| Value (enum)   | pt-BR label            | en-US label            | ja-JP label (see 6.3)        | Behavior |
| :------------- | :--------------------- | :--------------------- | :--------------------------- | :------- |
| `BattleOnly`   | `Somente em batalhas`  | `Battles only`         | `戦闘のみ`                   | Meseta multiplier applies ONLY to Mesetas awarded as battle rewards. |
| `AnyGain`      | `Qualquer Meseta ganha`| `Any Meseta gained`    | `獲得したすべてのメセタ`     | Meseta multiplier applies to ANY increase of Mesetas (battle, chest, selling, quest/NPC gifts). |

Plus automated test scenarios that prove both modes (section 7).

**Default: `BattleOnly`.** Rationale: `.agents/skills/qa-validator/BASELINES.md` §6 says "Battle Rewards", and the owner's phrase "Somente em batalhas" is listed first.

**Scope decisions already taken (no further questions needed):**
1. The option affects **Mesetas only**. XP is only ever gained in battle in all three games, so XP behavior does NOT change and gets no new option. XP keeps today's delta-based scaling.
2. The option applies to **all three games** (PS1, PS2, PS4).
3. The option is **global** (one `UserSettings` field), not per game.
4. Multiplier values stay `0.5x, 1x, 2x, 4x`. Rounding and min-1 rule unchanged (`applyRewardMultiplier`).
5. Mesetas **spent** (decreases) are never touched.

---

## 2. Evidence / why this is needed

- Current Meseta scaling (all games) is a **RAM delta poller**: any positive Meseta increase is multiplied. Files:
  - PS1: `src/hooks/ps1_ram_map.hpp`, class `Ps1LiveRewardScaler` (+ Z80 hook at PC `0x2925` in `src/recomp_runtime/sms_machine.hpp`, `runFrame`).
  - PS2: `src/hooks/ps2_ram_map.hpp`, class `Ps2LiveRewardScaler`.
  - PS4: `src/hooks/ps4_ram_map.hpp`, class `Ps4LiveRewardScaler`.
- Playtest run 2026-12-11 (`tools/qa/playtest_driver.mjs`) on PS4: Mesetas went `500 -> 900` BEFORE any battle (Principal conversation / Hahn recruit), i.e. a non-battle gain of +100 was multiplied by 4. This proves the current behavior is effectively `AnyGain`, while BASELINES.md documents "Battle Rewards".
- PS1 New Game starts with **0** Mesetas (the "50" is the first chest in the first dungeon). Older docs claiming "50 starting Mesetas" were corrected in `ORIGINAL_GAME_KNOWLEDGE.md`.

---

## 3. Data model changes

### 3.1 `src/core/settings.hpp`
Add before `struct UserSettings`:
```cpp
enum class MesetaMultiplierScope {
    BattleOnly = 0,   // Default
    AnyGain    = 1
};
```
Add field at the end of `UserSettings` (keep existing order, do not reorder fields):
```cpp
MesetaMultiplierScope mesetaScope = MesetaMultiplierScope::BattleOnly;
```

### 3.2 Persistence
Every existing setting follows the path of `autosaveEnabled`. The implementer MUST run `git grep -n autosaveEnabled` and add `mesetaScope` at EVERY place where `autosaveEnabled` is read/written/serialized (settings file load/save, `config/default_settings.json`, launcher, QA bridge state), serialized as the strings `"battle_only"` / `"any_gain"`. Missing key on load => `BattleOnly` (backward compatible with existing settings files).

### 3.3 `config/default_settings.json`
Add under `gameplay`: `"mesetaScope": "battle_only"`, and under `allowedValues`: `"mesetaScopes": ["battle_only", "any_gain"]`.
Update `tests/game_config_and_multipliers.test.mjs` to assert both (default and allowed list).

---

## 4. Menu changes — `src/ui/in_game_menu.hpp`

Current option rows (`buildOptionRows`) and `cycleOption` indexes:
`0 Style, 1 Scanlines, 2 Sharpen, 3 XP Mult, 4 Meseta Mult, 5 Aspect, 6 Show Maps, 7 Sound, 8 Autosave, 9 Language, then Back/Resume rows`.

New layout — insert the new row **immediately after the Meseta Multiplier row** (new index 5) and shift the rest:
`0 Style, 1 Scanlines, 2 Sharpen, 3 XP Mult, 4 Meseta Mult, 5 **Meseta Scope (NEW)**, 6 Aspect, 7 Show Maps, 8 Sound, 9 Autosave, 10 Language`.

Required edits:
1. `buildOptionRows`: add the row; labels:
   - pt-BR title: `Aplicar Multiplicador de Mesetas`, en-US: `Apply Meseta Multiplier`, ja-JP: `メセタ倍率の適用範囲`.
   - value text per table in section 1.
2. `cycleOption`: add `case 5` toggling `mesetaScope` (two values, either direction toggles); renumber old cases 5..9 to 6..10.
3. Update **every hard-coded row index** that depends on the old numbering:
   - `src/main.cpp` `--qa-audit` check `menu_labels_baseline` uses `rows43[5].value == L"4:3"` -> must become `rows43[6]`.
   - `src/platform/win32_window.hpp` ~L318-319 and any click/hit-test code using row indexes: inspect and update.
   - `tools/qa/playtest_driver.mjs` options navigation (uses cursor counts) — re-verify.
   - Run `git grep -n "buildOptionRows\|cycleOption\|rows\[" src tools tests` to find all users.
4. Row is visible in both the main-menu Options and the in-game pause overlay (same `buildOptionRows`).
5. If the Meseta Multiplier is `1x`, the row is still shown and selectable (no hiding logic).

---

## 5. Runtime behavior (exact semantics)

Let `scope = settings.mesetaScope`, `m = settings.mesetaMultiplier`.

### 5.1 PS1
- **`BattleOnly`**: Mesetas are scaled ONLY by the existing Z80 hook at PC `0x2925` (it scales the pending battle reward word at RAM `0xC2DD` before `AddMesetas`; sets `preScaledMesetasThisFrame`). The delta poller `Ps1LiveRewardScaler` MUST NOT scale Mesetas at all in this mode: in `update(...)`, when `scope == BattleOnly`, treat it as `mesetasAlreadyScaled = true` (just track `lastMesetas_ = curMesetas`). XP scaling by the poller is unchanged.
  - Known limitation to document in code: the hook matches ROM bytes `2A DD C2 .. CD 7A 29` (`rom[0x2925..0x292D]`). On ROM variants where the signature does not match, `BattleOnly` leaves Mesetas unscaled. This is acceptable and MUST be recorded in `docs/gameplay-modifiers-and-i18n.md`.
- **`AnyGain`**: current behavior (hook + poller with `mesetasAlreadyScaled` guard to avoid double scaling).
- `main.cpp` L1015-1025: pass `settings.mesetaScope` into the machine/scaler. The hook must stay active in BOTH modes (`machine.mesetaMultiplier = settings.mesetaMultiplier;` unchanged).
- Signature change: `Ps1LiveRewardScaler::update(ram, settings, mesetasAlreadyScaled)` reads `settings.mesetaScope` itself (settings already passed).

### 5.2 PS2 and PS4 (no Z80/68K hook exists)
There is no instruction-level battle-reward hook; only the RAM poller. To distinguish a battle reward from other gains the implementer MUST use a **battle-state discriminator** read from RAM:
1. Add to `ps2_ram_map.hpp` / `ps4_ram_map.hpp` an `isInBattle(ram)` function plus the RAM address constant(s) it uses.
2. **Discovery procedure (mandatory, do not guess addresses):** use the existing QA bridge `DUMP_MD_RAM` command. In the PS2 and PS4 playtest scenarios, dump work RAM at three moments — (a) overworld/town idle, (b) mid-battle, (c) the victory-reward screen — diff the dumps, and select a byte/word that is constant-different in battle vs. non-battle in BOTH games' runs. Record the address, the values, and the three dump file paths in `docs/gameplay-modifiers-and-i18n.md`.
3. The poller semantics in `BattleOnly`:
   - A Meseta increase is multiplied only if a **battle-reward window** is open: `inBattle` was true at any frame in the previous `kBattleRewardWindowFrames = 600` frames (10 s at 60 fps; the reward is credited on the victory screen shortly after battle state ends) — constant defined once in each header.
   - Increases outside the window are accepted unscaled (`prevMesetas_ = curMesetas`).
   - The window is re-armed each frame `inBattle` is true.
4. `AnyGain`: current behavior unchanged.
5. If the discriminator cannot be found reliably in a game, the implementer MUST NOT fake it: stop and report to the owner (do not ship `BattleOnly` that silently behaves as `AnyGain`).

### 5.3 Invariants that must hold in both scopes
- Warmup guards stay (PS2/PS4: `wasGameplayActive_` and `activeFrames_ > 60`).
- PS1 guard (done 2026-12-11): modes `curMode < 0x08 && savedMode < 0x08` never scale.
- Save-load must not scale: the first poll after a state/slot load re-baselines (call `reset(ram)` on load — it is already called at `main.cpp` ~L437/440/456/459/518-519; verify it is also called after `Continuar`/`Carregar Jogo`).
- Deltas `>= 10000` (PS1) / `>= 50000` (PS2/PS4) are treated as non-rewards (unchanged).
- Caps unchanged: 65535 (PS1), 9999999 (PS2/PS4).
- XP behavior unchanged.

### 5.4 Dead code
`RewardHooks::applyBattleRewards` (`src/hooks/game_ram_hooks.hpp`) is used only by a unit test. Either remove it and its test lines (`tests/cpp/test_runtime_core.cpp` ~L125-129) or leave a comment `// test-only`. Do not let it count as coverage.

---

## 6. Localization — `locales/pt-BR.json`, `en-US.json`, `ja-JP.json`
6.1 The menu currently builds labels inline in `in_game_menu.hpp`; follow that same pattern (inline `ja ? ... : pt ? ... : ...`). Do NOT introduce a new mechanism.
6.2 If the implementer adds locale keys, they MUST exist, non-empty, in all three files (enforced by `tests/game_config_and_multipliers.test.mjs`).
6.3 Japanese strings in the table (section 1) are proposed; mark them in the commit message as "needs native review".

---

## 7. Test scenarios (all mandatory)

### 7.1 C++ unit tests — `tests/cpp/test_runtime_core.cpp` (ctest `AlgolCoreUnitTests`)
Reuse the matrix helpers already added (`kMults`, `expectedGain`). For each multiplier `m in {0.5,1,2,4}` and each scope:

| # | Game | Scope | Setup | Action | Expected |
|---|------|-------|-------|--------|----------|
| U1 | PS1 | AnyGain | mode `0x08`, Mesetas 200 | +10 via RAM, `update(..., false)` | `200 + expectedGain(10,m)` |
| U2 | PS1 | BattleOnly | same | +10 via RAM, `update(..., false)` | stays `210` (poller ignores Mesetas); XP still scaled |
| U3 | PS1 | BattleOnly | mode `0x04`, saved `0x0B` | Z80 hook flag `preScaled=true`, Mesetas written already scaled | unchanged (no double scaling) |
| U4 | PS2 | AnyGain | warmup forced, `inBattle=false` | +10 Mesetas | scaled |
| U5 | PS2 | BattleOnly | warmup forced, `inBattle=false`, no prior battle | +10 Mesetas | unscaled (`+10`) |
| U6 | PS2 | BattleOnly | `inBattle=true` for N frames, then false | +10 within 600 frames | scaled |
| U7 | PS2 | BattleOnly | same as U6 | +10 at frame 601 after battle ended | unscaled |
| U8 | PS4 | all of U4-U7 repeated with PS4 RAM map | | | same |
| U9 | all | both | XP gain with either scope | | XP scaling identical in both scopes |
| U10 | all | both | Mesetas decrease (purchase) | | never altered |
| U11 | all | both | `m = 1.0` | any gain | never altered |
| U12 | settings | — | `UserSettings{}` | read `mesetaScope` | `BattleOnly` |
| U13 | menu | — | `buildOptionRows` / `cycleOption(index 5)` | toggle twice | `BattleOnly -> AnyGain -> BattleOnly`; row count = old + 1; row 6 value is `"4:3"` (aspect) |

### 7.2 `--qa-audit` checks — `src/main.cpp`
Add checks emitted via `emit(id, ok, detail)`: `meseta_scope_ps1`, `meseta_scope_md` (covering U1-U8 subsets with `4x`), and update `menu_labels_baseline` for the new index. Total checks becomes 14 + 2 = 16 (update docs that cite counts).

### 7.3 Node tests (`npm test`)
- `tests/game_config_and_multipliers.test.mjs`: defaults/allowed values for `mesetaScope` (3.3); locale parity still green.
- New `tests/meseta_scope_spec.test.mjs`: parses `config/default_settings.json` and `src/ui/in_game_menu.hpp` text and asserts the row label strings `Aplicar Multiplicador de Mesetas`, `Somente em batalhas`, `Qualquer Meseta ganha` exist.

### 7.4 Real playtest — `tools/qa/playtest_driver.mjs`
Add a QA bridge command `SET_MESETA_SCOPE <battle|any>` in `src/main.cpp` (next to `SET_MULT`, ~L625) acking `QA_ACK|SET_MESETA_SCOPE|<value>`, and expose `mesetaScope` in the `QA_STATE` JSON.
New steps (use `SET_MULT 4 4`):
1. **PS4 non-battle gain, `battle`**: Piata, `SET_MESETA_SCOPE battle`; talk to the Principal / recruit Hahn (the sequence that previously produced `500 -> 900`). Assert Mesetas gain equals the **unscaled** amount (expected `500 -> 600`, i.e. +100; if the real unscaled value differs, record it once from a `1x` run and hard-code it).
2. **PS4 same sequence, `any`**: assert gain is exactly `4x` the unscaled amount (`+400`).
3. **Battle reward A/B (replaces the weak fixed thresholds)**: For PS1, PS2, PS4 run the SAME deterministic battle twice from the same save slot (create a manual save immediately before the encounter via the QA bridge, then load it): once with `SET_MULT 1 1`, once with `SET_MULT 4 4`. Assert `deltaXp4 == applyRewardMultiplier(deltaXp1, 4)` and `deltaMeseta4 == applyRewardMultiplier(deltaMeseta1, 4)` in BOTH scopes. Replace the thresholds `xpDelta >= 4`, `dXp >= 12 / dM >= 20`, `dXp >= 20 / dM >= 16`.
   - If battles are not deterministic after a load (RNG), seed the RNG: add a QA bridge command `SET_RNG_SEED` only if the game RAM RNG location is identified; otherwise assert on rewards by RAM-reading the enemy reward before scaling (document the chosen approach).
4. **Load-save guard**: load a manual save that has Mesetas > 0 with `4x` and `any`; assert Mesetas immediately after load equals the saved value (no scaling on load).
5. **Chest/sale (PS1) in `any`**: assert the 50-Mesetas chest in the first dungeon yields `200` at `4x` and `50` at `battle` (only if reachable by the driver; otherwise cover by U1/U2 and say so in the report).

### 7.5 QA Validator
`tools/qa/run_qa_validator.mjs` must still pass end-to-end; it reports `approvalState: AWAITING_USER_APPROVAL` — the report MUST be shown to the user before fixes are marked resolved (rule `04-qa-validation-loop.md`).

---

## 8. Documentation updates required in the implementation commit
1. `.agents/skills/qa-validator/BASELINES.md` §6 and §8: describe the scope option, default, both behaviors, new check counts, the A/B battle rule, and replace the stale "`npm test` (33/33)" / "`ctest` (2/2)" literals with "all pass" wording.
2. `.agents/rules/02-visuals-hud-and-gameplay.md` (L37-40) and `.agents/rules/03-mandatory-testing.md` (L21-22): add the option and the mandatory tests.
3. `docs/gameplay-modifiers-and-i18n.md` and `docs/testing-strategy.md`: behavior, discriminator addresses (5.2), hook signature limitation (5.1).
4. `AGENTS.md` "Gameplay Multipliers" row: mention the scope option.
5. Remove the TODO banner from this file and mark it `Status: IMPLEMENTED` with the commit hash.

---

## 9. Definition of Done (checklist)
- [ ] `UserSettings.mesetaScope` + persistence + default JSON (3.x)
- [ ] Menu row at index 5, all shifted indexes fixed (4)
- [ ] PS1 poller respects scope; hook active in both (5.1)
- [ ] PS2 and PS4 battle discriminators found with evidence, window logic (5.2)
- [ ] Unit tests U1-U13 pass (`ctest`)
- [ ] `--qa-audit` all PASS with the 2 new checks
- [ ] `npm test` all pass
- [ ] Playtest steps 7.4 pass, including A/B ratio battles in all 3 games
- [ ] Docs updated (8), commit made without ROMs/assets violating `AGENTS.md` rule 1
- [ ] QA report presented to the user for approval

## 10. Implementation order (recommended)
1. settings + persistence + JSON + Node tests -> 2. menu row + index fixes -> 3. PS1 scope logic + U1-U3 -> 4. PS2/PS4 discriminator discovery + logic + U4-U8 -> 5. remaining unit tests -> 6. audit checks -> 7. QA bridge command + playtest steps -> 8. docs -> 9. run `npm test`, `ctest`, `--qa-audit`, `npm run qa:validate` -> 10. present QA report.
