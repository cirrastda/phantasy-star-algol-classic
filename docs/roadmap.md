# Roadmap de Engenharia — Phantasy Star Algol Classic

## Fase 0 — Fundação, Documentação Agêntica e Pipeline Base *(Atual)*
- [x] Documentação agêntica (`AGENTS.md`, `.agents/rules/`, `.agents/skills/`).
- [x] Documentação técnica completa em `docs/`.
- [x] Arquivos editáveis de transição do Modo Classic (`transitions/00..03`).
- [x] Pipeline real de ingestão de ROMs (`.sms`, `.smd` com deinterleave, `.bin`, ignorando `.gsv`) + geração de `rom_manifest.json`.
- [x] Scaffolding do Recompilador Estático (extração de vetores Z80 e M68K + geração de stubs C++).
- [x] Estrutura C++20 + CMake + Shaders (`Classic / Sea of Stars`, `Scanlines`, `Sharpen`) + Locales (`pt-BR`, `en-US`, `ja-JP`).
- [x] Suíte de testes automatizados passando 100%.

## Fase 1 — Motor de Recompilação Estática (Z80 & M68K) *(Concluída)*
- [x] Disassembler e analisador de fluxo de controle (CFG) para Z80 (Sega Mapper 32 bancos — PS1).
- [x] Disassembler e CFG para Motorola 68000 (PS2 e PS4) com tabela de saltos indiretos e fallback interpretado.
- [x] Emissão de código C++20 compilável para as rotinas de boot, loop principal e VBlank de cada jogo (`build/generated_recomp/*_recomp_module.hpp`).
- [x] Testes automatizados de instrução-a-instrução e CFG em ROMs reais (Z80 & M68K test vectors).
- [x] Interface inicial do Launcher (`npm run launcher`): seleção/upload de ROMs, botão de Rebuild com log em tempo real, Menu Principal, preview das transições do Modo Classic, preview de HUD 4:3/16:9 e Opções persistentes.

## Fase 2 — Algol Unified Runtime (VDP, Áudio, Input & Save) *(Concluída)*
- [x] Backend gráfico Windows (seletor D3D11/Vulkan/OpenGL) com abstração de camadas VDP (SMS 256×192 + Mega Drive 320×224).
- [x] Áudio HLE/sintetizado (SN76489 PSG, YM2413 FM para PS1 JP, YM2612 FM para PS2/PS4).
- [x] Sistema unificado de controles (Teclado + XInput/Gamepad com mapeamento SMS/MD) e Saves (Save States CRC32 + Progresso Classic Mode).
- [x] Testes headless de boot (10 frames determinísticos) validados nas ROMs reais de PS1, PS2 e PS4.

## Fase 3 — HUD Sega Ages, Automap, Multiplicadores e Localização *(Concluída)*
- [x] Hooks de leitura de RAM para Party Status (HP/MP/Status) e Coordenadas/Fog-of-War de Mapa nos 3 jogos (`src/hooks/game_ram_hooks.hpp`).
- [x] Renderização do painel lateral direito em `4:3` e overlay translúcido em `16:9` (`src/hud/hud_renderer.hpp`).
- [x] Hooks de recompensa pós-batalha para XP e Mesetas (`0.5x`, `1x`, `2x`, `4x`) com tetos nativos por jogo.
- [x] Tabelas de overlay de tradução (`pt-BR`, `en-US`, `ja-JP`) para PS1, PS2 e PS4 com perfis de fonte acentuada/CJK (`src/i18n/translation_overlay.hpp` + `locales/rom_overlays/`).

## Fase 4 — Estilos Gráficos (6 Estilos) & Modo Classic (*Sea of Stars*) *(Estrutura Concluída)*
- [x] Implementação dos shaders e pipeline de remapeamento (`PS1`, `PS2`, `PS4`, `PS2 Remake`) em `shaders/` e `src/graphics/style_pipeline.hpp`.
- [x] Pipeline multi-pass `Classic` (normais 2D pixel-locked, iluminação dinâmica por planeta Palma/Motavia/Dezoris, emissive bloom, rim light).
- [x] Filtros `Scanlines` (`off`/`subtle`/`classic`/`strong`) e `Sharpen` independentes.
- [x] Testes de regressão visual determinísticos (golden-frame hashes em `tests/phase4_visual_regression.test.mjs`).

## Fase 5 — Modo Classic, Transições Narrativas e Empacotamento Windows *(Estrutura Concluída)*
- [x] Reprodutor cinematográfico de transições (`src/ui/transition_player.hpp`) e Menu Principal com desbloqueio progressivo (`src/ui/main_menu.hpp`).
- [x] Empacotador Windows ROM-free (`npm run package:windows` -> `tools/packaging/package_windows.mjs`) com verificação legal e manifesto SHA-256.

## Fase 6 — Implementação Completa Jogo a Jogo *(Em Andamento — 6.1 PS1 Iniciada)*
- [x] **6.1 Phantasy Star I (Master System — Z80)**: Core Z80 completo + Sega Mapper 32 bancos + SRAM + renderizador SMS Mode 4 (tiles/sprites 256×192 em `src/graphics/sms_vdp_renderer.hpp` e `tools/runtime/z80_sms_core.mjs`) + mapa de RAM PS1 (`src/hooks/ps1_ram_map.hpp`) — **boot real de 120 frames validado até a tela título com 5.815 bytes em VRAM, 28 cores em CRAM, 14 cores renderizadas e 593+ escritas de áudio PSG**.
- [ ] **6.1b Phantasy Star I — Janela Nativa & Tradução Completa**: Compilação Windows C++20 (MSVC/CMake + SDL2/D3D11) e extração/overlay completo de todos os diálogos de PS1.
- [ ] **6.2 Phantasy Star II (Mega Drive — M68K)**: Core 68000 completo, VDP YM7101, áudio YM2612/PSG, hooks reais de RAM e tradução completa.
- [ ] **6.3 Phantasy Star IV (Mega Drive — M68K)**: Core 68000 completo, VDP YM7101, áudio YM2612/PSG, hooks reais de RAM, tradução completa e integração final do Modo Classic.
