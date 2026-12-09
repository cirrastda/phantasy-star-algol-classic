# Phantasy Star Algol Classic

Projeto de **PC Static Recompilation (PC Recomp)** para **Windows** unificando a trilogia clássica do Sistema Solar Algol:

- **Phantasy Star I** *(Sega Master System — Z80)*
- **Phantasy Star II** *(Sega Mega Drive — Motorola 68000)*
- **Phantasy Star IV: The End of the Millennium** *(Sega Mega Drive — Motorola 68000)*

> **Aviso Legal:** Este repositório **não** contém ROMs nem assets protegidos por direitos autorais. O usuário fornece suas próprias ROMs localmente em `roms/` (pasta ignorada pelo Git), e o projeto valida, normaliza, recompila estaticamente e gera o executável nativo para Windows.

---

## Principais Recursos

- **Menu Unificado & Modo Classic**: Jogue **PS1**, **PS2** ou **PS4** separadamente, ou enfrente a trilogia em sequência no **Modo Classic** com telas narrativas de transição editáveis em `transitions/`.
- **6 Estilos Gráficos**: `Original` (padrão), `PS1` (8-bit), `PS2` (16-bit), `PS4` (16-bit), `PS2 Remake` (*Generation:2*) e **`Classic`** (pipeline HD-2D moderno inspirado em *Sea of Stars* com iluminação pixel-locked, normais 2D e emissive bloom).
- **Filtros Visuais**: `Scanlines` (CRT) e `Sharpen` (nitidez de bordas) configuráveis independentemente.
- **Exibição 4:3 (Estilo SEGA AGES) & 16:9**: Em `4:3`, o jogo fica ancorado à **esquerda** e a lateral **direita** exibe **Status do Grupo (HP/MP/Status)** + **Automap**. Em `16:9`, o Automap é exibido como **overlay flutuante translúcido** (com opção `Exibir Mapas: Sim / Não`).
- **Multiplicadores de XP e Mesetas**: `0.5x`, `1x`, `2x` e `4x` com arredondamento determinístico.
- **Localização**: `Português (pt-BR)`, `English (en-US)` e `日本語 (ja-JP)` aplicados via overlay não-destrutivo sobre a ROM informada.
- **Testes Automatizados Obrigatórios**: Cobertura desde ingestão de ROMs e recompilação estática até lógica de runtime, layout, transições e execução.

---

## Como Executar a Base Atual

```powershell
# 1. Abra a interface gráfica de Seleção de ROMs, Rebuild e Preview (http://127.0.0.1:4173)
npm run launcher

# 2. Execute toda a suíte de testes automatizados
npm test

# 3. Valide e normalize as ROMs (com deinterleave automático de .smd)
npm run rom:ingest

# 4. Gere os stubs C++20 de recompilação estática (Z80 e M68K)
npm run recomp:stub
```

---

## Documentação

- **Para Agentes de IA**: [`AGENTS.md`](./AGENTS.md), [`.agents/rules/`](./.agents/rules/) e [`.agents/skills/`](./.agents/skills/)
- **Documentação Técnica**: [`docs/README.md`](./docs/README.md)
