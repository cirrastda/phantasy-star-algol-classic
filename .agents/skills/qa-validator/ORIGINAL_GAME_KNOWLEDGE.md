# Original Phantasy Star Trilogy Knowledge Base (For QA Validation)

The QA Validator Agent must evaluate **Phantasy Star Algol Classic** using knowledge of both the **original 1987–1993 games** and **this project's enhancements**.

---

## 1. Phantasy Star I (Master System, 1987) — Gameplay & World Reference
- **Opening Sequence**:
  - Title Screen displays *PHANTASY STAR* logo + party portraits/crest. Pressing Start/Button 1 begins a New Game.
  - Opening cutscene: Nero is struck down by Lassic's Robotcops in **Camineet** and asks Alis to find **Odin** (`"Use the Laconia..."` / `"Odin"`).
  - Gameplay begins with **Alis Landale** (`Level 1`, `HP 16/16`, `MP 0/0`, `EXP 0`, `50 Mesetas`) in **Camineet** (`Palma`).
- **Camineet & Early Progression**:
  - Camineet has residential houses, Suelo's house (free heal), Weapon/Armor/Item shops, and a Spaceport guard blocking access until you have a Roadpass.
  - **Camineet Warehouse**: small early dungeon inside Camineet.
  - **Palma Overworld (`(82, 44)` outside Camineet)**:
    - Green grass plains, dark green forests, paved road leading west/south toward **Parolit `(70, 55)`** and **Spaceport `(54, 54)`**.
    - Early enemies around Camineet/Parolit: **Sworm** (`1 XP, 2 Meseta`), **Wing Eye** (`2 XP, 3 Meseta`), **Scorpion / Scorpius** (`3 XP, 4 Meseta`), **Owl Bear**.
    - **Odin's Cave `(76, 63)`** (southeast of Parolit): 3D first-person dungeon where Odin is petrified until revived with Alsulin (carried by Myau).
    - **Gothic `(67, 28)`** (reached via Spaceport tunnel) and **Triada Prison `(32, 76)`** where **Dr. Luveno** is rescued.
    - **Medusa's Tower `(22, 35)`** & **Medusa's Cave `(25, 45)`** near **Abion `(24, 48)`**.
    - **Baya Malay `(104, 18)`**, **Iala Cave `(104, 32)`**, **Naula Cave `(114, 6)`**.
- **3D Dungeons**:
  - First-person corridor view (`gameMode == 0x0A / 0x0B`), step-by-step grid (`16×16` per floor) with walls, doors, stairs, treasure chests, traps, NPCs, bosses, and secret passages.
- **What the Player Expects in Algol Classic**:
  - `4:3`: Left-anchored game + right cosmic-blue sidebar with Alis/Myau/Odin/Noah **portrait photos**, **`Level X`**, `HP`, `MP`, `EXP`, `MESETA`, and context-aware **Automap** (Overworld terrain + landmarks, Town, or 16×16 3D Dungeon map).
  - `16:9`: True unstretched `342×192` (`684×384` in 2× HD) extending the left/right edges of Camineet/Overworld/Dungeons — **never horizontally stretched**.
  - **7 Graphic Styles**: Visually distinct and **never blurry** on `PS1 Remake (Generation:1)` / `PS2 Remake (Generation:2)` / `Classic (HD-2D)`.
  - **Multipliers (`0.5x`, `1x`, `2x`, `4x`)**: Battle victories visibly multiply XP and Mesetas. PS1 New Game starts with **0 Mesetas** (the "50 Mesetas" is the **first treasure chest of the first dungeon**, NOT a starting value). See `docs/todo-meseta-multiplier-mode.md` for the planned `Battles Only / Any Meseta Gained` option.
  - **Saves**: Autosave + 20 manual slots, accurate town name (`Camineet` when in Camineet), overwrite prompt when saving to an occupied slot.

## 2. Phantasy Star II (Mega Drive, 1989) & IV (Mega Drive, 1993)
- **PS2**: Motavia (Paseo, Central Tower, Arima, Oputa, Zema, Kuran, Climatrol, Bio-Systems Lab), Dezoris (Skure, Esper Mansion, Noah/Lutz), Rolf/Nei/Rudo/Amy/Hugh/Anna/Kain/Shir. Early 16-bit cool steel-blue/slate aesthetic.
- **PS4**: Motavia (Piata, Aiedo, Kadary, Mile, Zema, Kuran), Dezoris (Ryuon, Tyler, Reshel, Meese, Esper Mansion, Garuberk Tower), Rykros, Chaz/Alys/Hahn/Rune/Gryz/Rika/Demi/Wren/Raja/Kyra/Seth. Late 16-bit warm sandstone/emerald + comic-panel cutscenes.
