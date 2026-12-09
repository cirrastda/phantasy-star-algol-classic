---
description: Rules for Graphic Styles, Filters, Sega Ages 4:3/16:9 HUD & Automap, Multipliers, and Classic Mode Transitions
---

# Rule: Visuals, HUD, Multipliers & Classic Mode

1. **Six Mandatory Graphic Styles**
   - `original` (default): Native visual presentation of each game.
   - `ps1`: Master System 8-bit 64-color palette & tile aesthetic across all 3 titles.
   - `ps2`: Early Mega Drive 16-bit high-contrast sci-fi palette & tile style.
   - `ps4`: Late Mega Drive 16-bit rich shading, portrait framing & vibrant palette.
   - `ps2_remake`: *Sega Ages 2500 Phantasy Star Generation:2* inspired high-res cel-shaded / clean sprite & enhanced UI presentation.
   - `classic`: Modern HD-2D / *Sea of Stars*-inspired multi-pass pixel-art shader pipeline:
     - Crisp integer-scaled pixels (NEVER blurry xBR/bilinear smudge).
     - Dynamic 2D normal-mapped lighting & directional light sources.
     - Pixel-locked bloom/glow for magic, lasers, and sci-fi terminals.
     - Subtle rim lighting, depth-aware ambient occlusion, and atmospheric color grading per planet (Palma, Motavia, Dezoris).

2. **Independent Post-Processing Filters**
   - `scanlines`: Configurable CRT scanline overlay (Off / Subtle / Classic / Strong).
   - `sharpen`: Edge-preserving pixel sharpen (Contrast Adaptive Sharpening / crisp subpixel edge filter).

3. **Display Aspect Ratio & Sega Ages-Inspired HUD**
   - **4:3 Mode**:
     - Game viewport is anchored to the **LEFT** side of the 16:9 window.
     - The **RIGHT** sidebar displays live Party Status (HP / MP / Level / Status effects per party member) AND the live Automap (when `showMaps == true`).
   - **16:9 Mode (Full Screen)**:
     - Game fills the widescreen viewport.
     - When `showMaps == true`, the Automap renders as a **floating, translucent overlay** in the corner (configurable opacity, default ~0.65).
   - **Show Maps toggle**: `Sim` (`true`) / `Não` (`false`).

4. **XP & Meseta Multipliers**
   - Supported values: `0.5`, `1.0` (default), `2.0`, `4.0`.
   - Formula: if `base <= 0` return `0`; otherwise `max(1, round(base * multiplier))`.
   - Applies symmetrically to PS1, PS2, and PS4 battle reward hooks.

5. **Classic Mode & Editable Transitions**
   - Sequence: `[00_intro_algol]` → **PS1** → `01_ps1_to_ps2` → **PS2** → `02_ps2_to_ps4` → **PS4** → `03_epilogue_algol`.
   - Every transition MUST live in its own file under `transitions/` with structured slides, text transition effects (`fade`, `typewriter`, `starfield_scroll`, `crossfade`), timing, and localized text keys (`pt-BR`, `en-US`, `ja-JP`).
