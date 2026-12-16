# Estratégia de Testes Automatizados (Obrigatório em Todas as Etapas)

Testes automatizados são **obrigatórios** em todas as fases do **Phantasy Star Algol Classic**, desde a validação inicial das ROMs até a execução do jogo recompilado.

---

## Pirâmide de Testes por Etapa

| Etapa | O que é Testado | Tecnologia / Runner | Arquivo / Local |
| :--- | :--- | :--- | :--- |
| **1. Ingestão de ROMs** | Parsing de cabeçalho SMS (`TMR SEGA`), deinterleave `.smd` (blocos 16 KiB), parsing Mega Drive (`SEGA MEGA DRIVE`/`SEGA GENESIS`), ignorar sidecars (`.gsv`), validação com ROMs reais em `roms/` e fixtures sintéticas para CI sem ROM. | `node --test` | `tests/rom_pipeline.test.mjs` |
| **2. Recompilador Estático** | Extração de vetores Z80 (`0x0000`, NMI `0x0066`, IRQ `0x0038`) e M68K (SSP `0x000000`, PC `0x000004` Big-Endian), geração determinística de stubs C++20. | `node --test` | `tests/recomp_vectors.test.mjs` |
| **3. Configurações, Multiplicadores e Layout HUD** | Fórmula de XP/Mesetas (`0.5x`, `1x`, `2x`, `4x`, arredondamento, piso `1`), geometria `4:3` (esquerda + sidebar direita) e `16:9` (overlay translúcido), validação dos 7 estilos gráficos, filtros e chaves `pt-BR`/`en-US`/`ja-JP`. XP deve ser multiplicado antes de diálogo, soma e threshold de level-up; o QA não pode misturar essa prova com menu/save e deve interromper ao observar o aumento de XP. | `node --test` + CTest + `qa:validate` | `tests/game_config_and_multipliers.test.mjs`, `tests/phase3_hud_hooks_i18n.test.mjs`, `tests/cpp/`, `tools/qa/playtest_driver.mjs` |
| **4. Transições do Modo Classic** | Validação de schema de todos os arquivos em `transitions/*.json`, efeitos válidos, ordem sequencial da trilogia e cobertura de idiomas. | `node --test` | `tests/transitions.test.mjs` |
| **5. Integridade do Projeto & Documentação** | Presença e validade de `AGENTS.md`, `.agents/rules/`, `.agents/skills/`, `docs/`, `shaders/`, `CMakeLists.txt` e `.gitignore` protegendo ROMs. | `node --test` | `tests/project_structure.test.mjs` |
| **6. Execução do Jogo (Runtime & Headless)** | Boot headless de PS1/PS2/PS4 por N frames, verificação de framebuffer golden-hash, hooks de Party Status, Automap e gatilho de transição do Modo Classic. | CTest (C++20) | `tests/cpp/test_runtime_core.cpp` (e futuros testes headless) |

---

## Comandos de Execução

```powershell
# Suíte completa de pipeline, recomp, config, transições e estrutura
npm test

# Verificação completa (testes + ingestão real das ROMs em roms/)
npm run verify:all

# Testes nativos C++20 (quando MSVC + CMake estiverem instalados)
cmake --preset windows-x64-debug
cmake --build --preset windows-x64-debug
ctest --preset windows-x64-debug --output-on-failure
```
