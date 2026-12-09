---
description: Rules for PC Static Recompilation, ROM legal hygiene, and multi-format ROM ingestion (SMS, SMD, BIN)
---

# Rule: PC Static Recompilation & ROM Integrity

1. **Zero Copyrighted Content in VCS**
   - Never commit `.sms`, `.smd`, `.bin`, `.gen`, `.gsv`, `.srm`, extracted tiles, music, or scripts derived from retail ROMs.
   - All user-provided ROMs live strictly inside `roms/` (gitignored), and all generated/deinterleaved binaries and recompiled C++ files live strictly inside `build/` (gitignored).

2. **True Static Recompilation Architecture**
   - **Phantasy Star I (Master System)**: Z80 static recompiler translating banked 16 KiB Sega Mapper ROM code into native C++ functions operating on `Z80Context`, linked with an SMS VDP + PSG/YM2413 HLE runtime.
   - **Phantasy Star II & IV (Mega Drive)**: Motorola 68000 static recompiler translating big-endian 68k instructions into native C++ functions operating on `M68kContext` (with big-endian memory access helpers and fallback interpreter for unresolved dynamic jumps), linked with a Mega Drive VDP + YM2612/PSG runtime.
   - Game-specific hooks (XP/Meseta multipliers, Automap RAM readers, Party Status readers, Translation text injectors, Classic Mode completion triggers) MUST be implemented as clean runtime hooks—never as destructive hard-patched ROMs distributed in git.

3. **ROM Normalization Requirements**
   - **`.sms` (Master System)**: Validate `TMR SEGA` header at `0x7FF0` (or `0x3FF0`/`0x1FF0`), read product code & region nibble, detect 512 KiB Sega Mapper banking. Support both Export/Brazil (e.g. TecToy PT-BR) and Japan (YM2413 FM capable) dumps.
   - **`.smd` (Super Magic Drive)**: Detect 512-byte header (`0x08..0x09 == 0xAA 0xBB` or `(size - 512) % 16384 == 0`), strip header, and deinterleave each 16 KiB block (odd bytes in first 8 KiB, even bytes in second 8 KiB) into raw big-endian Mega Drive binary.
   - **`.bin` / `.md` (Raw Mega Drive)**: Validate `SEGA MEGA DRIVE` or `SEGA GENESIS` at `0x100`, parse domestic/overseas title (`0x120..0x17F`) and product code (`0x180..0x18D`).
   - **Non-ROM sidecar files** (e.g., `.gsv` save states/SRAM): Must be gracefully classified as `ignored_sidecar`, never crash the pipeline.
