# Phantasy Star Algol Classic — Documentação Técnica

**Phantasy Star Algol Classic** é um projeto de **PC Static Recompilation (PC Recomp)** para **Windows** que unifica a trilogia clássica do Sistema Solar Algol em um único executável nativo moderno:

- **Phantasy Star I** (Sega Master System — 1987)
- **Phantasy Star II** (Sega Mega Drive / Genesis — 1989)
- **Phantasy Star IV: The End of the Millennium** (Sega Mega Drive / Genesis — 1993)

Assim como os projetos modernos de PC Recomp (*N64Recomp*, *Zelda 64: Recompiled*, *GenesisRecomp*), este repositório **não distribui ROMs nem assets protegidos por direitos autorais**. O usuário fornece suas próprias ROMs localmente na pasta `roms/`, e o pipeline do projeto valida, normaliza, recompila estaticamente o código de máquina (Z80 e Motorola 68000) para C++20 e compila o binário nativo de Windows.

---

## Índice da Documentação

1. [Arquitetura de PC Recomp (`architecture.md`)](./architecture.md)
2. [Pipeline de ROMs e Formatos Suportados (`rom-pipeline.md`)](./rom-pipeline.md)
3. [Menu Principal, Modo Classic e Transições (`classic-mode.md`)](./classic-mode.md)
4. [Estilos Gráficos, Estilo Classic (Sea of Stars) e Filtros (`visual-styles-and-shaders.md`)](./visual-styles-and-shaders.md)
5. [Exibição 4:3 / 16:9, HUD Lateral (Sega Ages) e Automap (`display-and-hud.md`)](./display-and-hud.md)
6. [Multiplicadores de XP/Mesetas e Localização PT-BR/EN/JA (`gameplay-modifiers-and-i18n.md`)](./gameplay-modifiers-and-i18n.md)
7. [Estratégia de Testes Automatizados (`testing-strategy.md`)](./testing-strategy.md)
8. [Roadmap de Engenharia (`roadmap.md`)](./roadmap.md)

---

## Guia Rápido (Desenvolvimento)

```powershell
# 1. Coloque suas ROMs na pasta local gitignored `roms/`
# 2. Valide e normalize as ROMs (inclui deinterleave automático de .smd)
npm run rom:ingest

# 3. Gere os stubs iniciais de recompilação estática C++
npm run recomp:stub

# 4. Execute toda a suíte de testes automatizados
npm test
```
