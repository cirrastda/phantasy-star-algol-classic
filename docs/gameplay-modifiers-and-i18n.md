# Multiplicadores de Gameplay (XP / Mesetas) e Localização (i18n)

## 1. Multiplicadores de XP e Mesetas

Para permitir tanto uma experiência purista quanto uma progressão mais ágil (ou mais desafiadora), o menu de opções oferece controles independentes para:

- **Multiplicador de XP**: `0.5x`, `1x` *(padrão)*, `2x`, `4x`
- **Multiplicador de Mesetas**: `0.5x`, `1x` *(padrão)*, `2x`, `4x`

### Regra de Arredondamento Determinístico

```text
se valor_base <= 0:
    retorna 0
senão:
    retorna max(1, round(valor_base * multiplicador))
```

- **Proteção contra zero**: Com `0.5x`, uma recompensa base de `1 XP` ou `1 Meseta` arredonda para `1` (nunca zera uma vitória válida).
- **Proteção contra overflow**: O resultado é limitado ao teto nativo de cada jogo (ex.: `65535` em campos de 16 bits no PS1 ou `9999999` em campos de 32 bits em PS2/PS4).
- **Ponto de Interceptação**: Aplicado no hook de recompensa pós-batalha do runtime recompilado (`RewardHooks::applyXpMultiplier` / `RewardHooks::applyMesetaMultiplier`), funcionando de forma idêntica nos 3 jogos.

---

## 2. Sistema de Localização (`pt-BR`, `en-US`, `ja-JP`)

O jogo possui a opção **Idioma** com suporte inicial a:
- **Português (`pt-BR`)**
- **English (`en-US`)**
- **日本語 (`ja-JP`)**

### Como Funciona o Translate Overlay sobre Qualquer ROM

Um dos diferenciais do **Phantasy Star Algol Classic** é que o usuário pode fornecer ROMs de **qualquer região** (ex.: PS1 do Japão + PS2 traduzido + PS4 americano ou brasileiro). Em vez de exigir uma ROM específica de um único idioma:

1. **Detecção do Idioma Base**: O `rom_manifest.json` registra a região/idioma detectado de cada ROM fornecida.
2. **Camada de UI & Transições (`locales/*.json` + `transitions/*.json`)**: Todos os menus, HUD lateral, legendas de mapa e telas de transição do Modo Classic usam diretamente o idioma escolhido.
3. **Overlay de Tradução In-Game (Non-Destructive Hook)**:
   - Quando o idioma selecionado pelo usuário **difere** do idioma nativo da ROM (ou quando o usuário ativa a tradução unificada), o runtime intercepta o ponteiro de diálogo/menu no momento da renderização de texto (via tabela de IDs de string por jogo) e substitui o texto em memória pela entrada correspondente do pacote de tradução (`locales/rom_overlays/<game>/<lang>.json`), usando fonte Unicode/acentuação completa (incluindo `á, é, í, ó, ú, ã, õ, ç` em Português e Hiragana/Katakana/Kanji em Japonês).
   - A ROM original em disco **jamais é modificada**.


## TODO: Meseta multiplier scope option

Planned option **Aplicar Multiplicador de Mesetas** (**Somente em batalhas** default / **Qualquer Meseta ganha**). Not implemented yet. Complete specification, test matrix and definition of done: [todo-meseta-multiplier-mode.md](todo-meseta-multiplier-mode.md).

