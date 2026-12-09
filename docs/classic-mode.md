# Menu Principal, Modo Classic e Sistema de Transições

## 0. Tela Inicial do Builder (`npm run launcher`)

Antes da primeira execução (ou quando o usuário quiser trocar uma ROM ou mudar a API gráfica), o **Algol Builder** (`tools/launcher/`) exibe **apenas o essencial de build**:
1. **Idioma** (`Português`, `English`, `日本語`).
2. **Placa Gráfica / API de Renderização** (`Automático`, `Direct3D 11`, `Vulkan`, `OpenGL 4.5`).
3. **Seleção/upload dos 3 slots de ROM** (**Phantasy Star I `.sms`**, **Phantasy Star II `.smd`/`.bin`**, **Phantasy Star IV `.bin`/`.smd`**) com validação em tempo real e deinterleave automático `.smd`.
4. Botão **Recompilar / Buildar** (`POST /api/rebuild`), exibindo o log da ingestão + recompilação estática Z80/M68K.

Todas as opções de gameplay e visualização (**Menu Principal**, **Modo Classic**, **Estilos Gráficos**, **Scanlines/Sharpen**, **HUD 4:3/16:9**, **Exibir Mapas** e **Multiplicadores de XP/Mesetas**) ficam **dentro do jogo**, não no Builder.

---

## 1. Fluxo do Menu Principal

Ao abrir **Phantasy Star Algol Classic**, o jogador encontra um menu unificado temático do Sistema Solar Algol com as seguintes entradas:

1. **Modo Classic (Trilogia Completa)** — Joga a saga em sequência contínua com telas narrativas de transição entre os milênios.
2. **Phantasy Star I** — Inicia diretamente o clássico de Master System.
3. **Phantasy Star II** — Inicia diretamente a aventura em Motavia (Mega Drive).
4. **Phantasy Star IV** — Inicia diretamente *The End of the Millennium* (Mega Drive).
5. **Opções** — Estilo Gráfico, Filtros (Scanlines / Sharpen), Proporção (4:3 / 16:9), Exibir Mapas (Sim / Não), Multiplicadores de XP e Mesetas, Idioma (PT-BR / EN / JA).

---

## 2. Fluxo do Modo Classic

```mermaid
flowchart LR
    INTRO["00_intro_algol.json<br/>(Abertura)"] --> PS1["Phantasy Star I"]
    PS1 --> T1["01_ps1_to_ps2.json<br/>(1.000 Anos Depois)"]
    T1 --> PS2["Phantasy Star II"]
    PS2 --> T2["02_ps2_to_ps4.json<br/>(O Grande Colapso)"]
    T2 --> PS4["Phantasy Star IV"]
    PS4 --> EPI["03_epilogue_algol.json<br/>(Epílogo de Algol)"]
```

### Detecção de Conclusão de Título
Cada jogo recompilado expõe um **Hook de Conclusão** (`onGameCompleted(GameId)`) disparado ao finalizar os créditos finais (ou mediante gatilho de teste em modo debug). No **Modo Classic**, esse evento:
1. Salva o progresso da campanha Classic (`classic_campaign.json`, registrando tempo total, estatísticas e marcos desbloqueados).
2. Carrega automaticamente o arquivo de transição correspondente em `transitions/`.
3. Ao término da transição, inicializa o próximo título da trilogia preservando todas as preferências visuais, de idioma e de multiplicadores do jogador.

---

## 3. Arquivos de Transição Editáveis (`transitions/`)

Cada transição possui seu **próprio arquivo JSON independente** para que o roteiro narrativo possa ser preenchido, revisado ou expandido a qualquer momento sem recompilar o código:

- `transitions/00_intro_algol.json` — Prólogo opcional do Modo Classic antes de PS1.
- `transitions/01_ps1_to_ps2.json` — Transição entre **Phantasy Star I** e **Phantasy Star II** (os 1.000 anos entre Alis e Rolf / Mother Brain).
- `transitions/02_ps2_to_ps4.json` — Transição entre **Phantasy Star II** e **Phantasy Star IV** (a destruição de Palma, o Grande Colapso e o milênio até Chaz).
- `transitions/03_epilogue_algol.json` — Epílogo final após a conclusão de **Phantasy Star IV**.

### Efeitos de Transição de Texto Suportados

Cada slide dentro de um arquivo de transição pode configurar:
- `effectIn`: `"fade_in"`, `"typewriter"`, `"starfield_rise"`, `"slide_up_fade"`, `"glow_reveal"`
- `effectOut`: `"fade_out"`, `"crossfade"`, `"dissolve_stars"`, `"slide_out_fade"`
- `background`: `"starfield_algol"`, `"palma_orbit"`, `"motavia_ruins"`, `"rykro_cosmos"`
- `durationMs`, `typingSpeedMs`, `skippable`
- `text`: objeto multilíngue (`pt-BR`, `en-US`, `ja-JP`) pronto para preenchimento livre.
