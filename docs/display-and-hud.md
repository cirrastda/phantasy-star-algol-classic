# Exibição (4:3 e 16:9), HUD Lateral (Sega Ages) e Automap

## 1. Modos de Proporção (`AspectRatio`)

O jogador pode alternar em tempo real entre **`4:3`** e **`16:9`**:

### Modo `4:3` (Inspirado no *SEGA AGES Phantasy Star*)

Diferente de emuladores comuns que apenas centralizam a imagem com barras pretas desperdiçadas, no modo **4:3** o jogo fica ancorado à **ESQUERDA** da tela 16:9, utilizando toda a faixa lateral **DIREITA** como um painel tático inteligente:

```text
+------------------------------------------+------------------+
|                                          |  PARTY STATUS    |
|                                          |  [Alis]  Lv 14   |
|                                          |  HP 112/120      |
|              GAME VIEWPORT               |  MP  38/45  [OK] |
|               (4:3 LEFT)                 |  [Myau]  Lv 13   |
|                                          |  HP  88/90  [OK] |
|                                          +------------------+
|                                          |  AUTOMAP (if ON) |
|                                          |  +------------+  |
|                                          |  |  . . # .   |  |
|                                          |  |  . @ . #   |  |
|                                          |  +------------+  |
|                                          |  Motavia - B1F   |
+------------------------------------------+------------------+
```

- **Painel Superior Direito — Status do Grupo (Sempre visível em 4:3)**:
  - Cartões em estilo RPG moderno azul-cósmico com borda dourada/ciano e tipografia anti-aliased: **retrato do personagem** (`assets/portrait_*.jpg`), Nome, **`Level X`** explícito, barras gradientes e valores numéricos de **HP atual / HP máximo**, **MP/TP atual / MP/TP máximo**, e badge de **MESETA**.
  - Lido diretamente da RAM do jogo recompilado via hooks de memória (`PartyStatusSnapshot`), sem atraso de frame.
- **Painel Inferior Direito — Mapa Contextual & Automap (Quando `Exibir Mapas = Sim`)**:
  - **Em Dungeon 3D**: alterna automaticamente para o **Automap 16×16** em tempo real (`DUNGEON • B<n>F`), detectando tanto o estado de entrada quanto o loop ativo (`0x0A` / `0x0B` / `0xC316 == 0x0B`), marcando paredes, portas, escadas, baús e seta direcional.
  - **Em Cidade**: utiliza as coordenadas salvas de Overworld (`0xC313`/`0xC311`) para localização no planeta e exibe o mapa local da cidade com zoom a partir da RAM (`0xCC00..0xCFFF`).
  - **No Overworld**: exibe o terreno real ao vivo (`0xCC00..0xCFFF`: oceanos, rios, planícies, florestas, desertos, neve, montanhas e estradas) com zoom `±16` tiles ao redor do jogador e marcadores das cidades/cavernas próximas.
  - Se `Exibir Mapas = Não`, a área inferior exibe apenas a moldura temática de Algol / resumo de objetivo e planeta atual.

---

### Modo `16:9` (Full Screen / Widescreen)

- O viewport do jogo ocupa toda a largura `16:9` (com extensão horizontal de câmera/tiles onde suportado pela VDP recompilada, ou preenchimento limpo).
- **Automap Flutuante Translúcido (Quando `Exibir Mapas = Sim`)**:
  - Renderizado de forma **suspensa e translúcida** no canto superior direito da tela (opacidade configurável, padrão `0.65`), permitindo visualizar o mapa sem obstruir a exploração ou batalhas.
  - Quando `Exibir Mapas = Não`, a tela fica 100% limpa.

---

## 2. Opção de Controle de Mapa

- **Exibir Mapas**: `Sim` (`true`, padrão) | `Não` (`false`).
- Pode ser alternado no menu de opções ou via tecla de atalho rápida durante o jogo (ex.: `M` ou botão dedicado no controle).

---

## 3. Contrato Geométrico (Testado Automatizadamente)

O módulo de layout (`src/hud/layout_calculator.hpp` e espelhado nos testes) garante:
- Em `4:3` numa janela `1920x1080`:
  - `gameViewport`: `x = 0, y = 0, width = 1440, height = 1080` (exatamente 4:3 ancorado à esquerda).
  - `sidebarRect`: `x = 1440, y = 0, width = 480, height = 1080`.
  - `partyStatusRect`: metade superior do `sidebarRect`.
  - `automapRect`: metade inferior do `sidebarRect` (se `showMaps == true`).
- Em `16:9` numa janela `1920x1080`:
  - `gameViewport`: `x = 0, y = 0, width = 1920, height = 1080`.
  - `sidebarRect`: vazio (`width = 0`).
  - `automapRect`: retângulo flutuante no canto superior direito com `translucent = true` e `opacity = 0.65` (se `showMaps == true`).
