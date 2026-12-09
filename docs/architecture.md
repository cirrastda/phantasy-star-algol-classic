# Arquitetura — PC Static Recompilation (Windows)

## 1. Visão Geral

**Phantasy Star Algol Classic** combina dois recompiladores estáticos especializados sob um único **Algol Unified Runtime** em **C++20** para Windows (x64):

```mermaid
flowchart TD
    U["ROMs do Usuário (roms/)"] --> ING["ROM Pipeline (Detecção, Validação, SMD Deinterleave)"]
    ING --> MAN["rom_manifest.json + ROMs Normalizadas"]
    MAN --> Z80["Z80 Static Recompiler (Phantasy Star I - SMS)"]
    MAN --> M68K["M68K Static Recompiler (Phantasy Star II & IV - MD)"]
    Z80 --> GEN["Código C++20 Gerado (build/generated_recomp/)"]
    M68K --> GEN
    GEN --> RT["Algol Unified Runtime (C++20 + SDL2/D3D11/Vulkan)"]
    RT --> VDP["VDP Abstraction + Graphic Style Pipeline (6 Estilos)"]
    RT --> HUD["Display & HUD Engine (4:3 Sidebar / 16:9 Overlay)"]
    RT --> HOOKS["Runtime Hooks (XP/Meseta, Automap, Status, i18n, Classic Mode)"]
    VDP --> POST["Post-Processing (Scanlines + Sharpen)"]
    POST --> WIN["PhantasyStarAlgolClassic.exe (Windows x64)"]
```

---

## 2. Por que Recompilação Estática e não Emulação Tradicional?

| Aspecto | Emulador Tradicional | PC Static Recomp (Algol Classic) |
| :--- | :--- | :--- |
| **Execução da CPU** | Interpreta/JIT instruções em tempo de execução | Traduz instruções Z80 e 68000 *ahead-of-time* para C++20 nativo compilado com MSVC/Clang |
| **Integração entre jogos** | Processos/cores isolados | Único executável nativo com transição fluida no **Modo Classic** |
| **Hooks de Gameplay** | Patches binários frágeis ou cheats | Hooks tipados em C++ (XP/Meseta, Automap RAM, Party Status, Tradução) |
| **Pipeline Gráfico** | Pós-processamento apenas sobre o framebuffer final | Acesso direto a camadas de tiles, sprites, paletas e profundidade para os 6 estilos gráficos (incluindo *Classic / Sea of Stars*) |

---

## 3. Subsistema Z80 (Phantasy Star I — Master System)

- **CPU**: Zilog Z80A @ 3.58 MHz.
- **Mapeamento de Memória**: Sega Mapper com bancos de 16 KiB (`0x0000–0x3FFF` slot 0, `0x4000–0x7FFF` slot 1, `0x8000–0xBFFF` slot 2, registradores `0xFFFC–0xFFFF`). PS1 usa 512 KiB (32 bancos).
- **Recompilação**: Cada rotina descoberta por análise estática + tabela de símbolos vira uma função C++ `void ps1_bankXX_YYYY(Z80Context& ctx, SmsBus& bus)`. Saltos indiretos (`JP (HL)`, jump tables) usam tabela de despacho rápida com fallback seguro para interpretador Z80 em endereços dinâmicos não mapeados.
- **Vídeo & Áudio**: VDP SMS (256x192, 64 cores) abstraído em camadas semânticas (Background, Sprites, First-Person Dungeon Wall Renderer) + SN76489 PSG e suporte opcional ao chip FM **YM2413** (presente na ROM japonesa de PS1).

---

## 4. Subsistema Motorola 68000 (Phantasy Star II & IV — Mega Drive)

- **CPU Principal**: Motorola 68000 @ 7.67 MHz (Big-Endian, barramento de 24 bits).
- **Co-processador de Áudio**: Z80 secundário + YM2612 (FM) + SN76489 (PSG), encapsulado via HLE de driver de som + sintetizador de alta precisão.
- **Recompilação**: Instruções 68k são traduzidas para C++ operando sobre `M68kContext` (`d0..d7`, `a0..a7`, `sr`, `pc`) com macros explícitas de conversão big-endian (`read_be16`, `read_be32`).
- **Tamanhos de ROM**:
  - **Phantasy Star II**: 1 MiB (`1,048,576` bytes após remoção do cabeçalho/deinterleave `.smd`).
  - **Phantasy Star IV**: 3 MiB (`3,145,728` bytes, raw big-endian `.bin`).
- **Vídeo**: VDP YM7101 (320x224, Plane A, Plane B, Window Plane, Sprites, Shadow/Highlight) abstraído em camadas independentes para permitir remapeamento de estilo gráfico, widescreen nativo 16:9 e iluminação 2D no modo *Classic*.

---

## 5. Algol Unified Runtime (`src/`)

- `src/core/`: Configurações persistentes, multiplicadores XP/Meseta, máquina de estados do Modo Classic, reprodutor de transições.
- `src/recomp_runtime/`: Contextos de CPU (`Z80Context`, `M68kContext`), barramentos de memória e hooks de leitura de estado (HP/MP/Status/Coordenadas de Mapa).
- `src/graphics/`: Pipeline de renderização multi-estilo + pós-processamento (`Scanlines`, `Sharpen`).
- `src/hud/`: Calculador de layout `4:3` (jogo à esquerda + painel lateral direito estilo Sega Ages) e `16:9` (mapa flutuante translúcido).
- `src/i18n/`: Motor de tradução não-destrutiva (`pt-BR`, `en-US`, `ja-JP`).
- `src/ui/`: Menu Principal (PS1, PS2, PS4, Modo Classic) e Menu de Opções em tempo real.
