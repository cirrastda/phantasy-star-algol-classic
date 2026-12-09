# Estilos Gráficos, Modo Classic (Estilo Sea of Stars) e Filtros

## 1. Os 6 Estilos Gráficos Selecionáveis

O jogador pode alterar o **Visual Gráfico** no menu de opções e aplicá-lo a qualquer um dos 3 títulos (inclusive jogando PS1 com estética de PS4, ou PS4 com estética 8-bit de PS1):

| Estilo (`GraphicStyle`) | Descrição | Implementação Técnica |
| :--- | :--- | :--- |
| **`original`** *(Default)* | Mantém o visual autêntico de cada jogo (SMS para PS1, MD para PS2 e PS4). | Pipeline nativo da VDP de cada título sem remapeamento de paleta/estilo. |
| **`ps1`** | Estética 8-bit do Master System em todos os jogos. | Quantização para a paleta de 64 cores RGB222 do SMS + dithering ordenado 2x2 + molduras de diálogo azuis clássicas com borda branca. |
| **`ps2`** | Estética 16-bit sci-fi de alto contraste de Phantasy Star II em todos os jogos. | Remapeamento para paleta RGB333 com curvas de contraste frio/azul-ciano de Motavia + grade de batalha holográfica característica de PS2. |
| **`ps4`** | Estética 16-bit tardia de Phantasy Star IV em todos os jogos. | Paleta vibrante de fim de geração MD, sombras ricas, molduras de diálogo com retratos estilo mangá e gradientes suaves de céu/fundo. |
| **`ps2_remake`** | Inspirado no *SEGA AGES 2500: Phantasy Star Generation:2* (PS2). | Sprites e tiles em resolução ampliada limpa (clean sprite replacement / vector-assisted outline), UI modernizada translúcida azul-cobalto, fundos de batalha ilustrados em alta definição. |
| **`classic`** *(Especial — Inspirado em Sea of Stars)* | Camadas modernas de iluminação e profundidade sobre pixel art nítida, elevando a trilogia ao padrão visual de RPGs modernos como *Sea of Stars* e *Octopath Traveler* sem destruir os pixels. | Pipeline multi-pass HD-2D detalhado abaixo. |

---

## 2. Estudo & Especificação do Modo Gráfico Especial: `Classic` (Estilo *Sea of Stars*)

O segredo visual de jogos como **Sea of Stars** não é "borrar" ou suavizar a pixel art com filtros xBR/hq4x (que dão aspecto plástico), mas sim **preservar pixels 100% nítidos em escala inteira** combinados com **camadas modernas de iluminação física 2D e atmosfera**.

### Pipeline Multi-Pass do Modo `Classic` (`shaders/classic_sea_of_stars.frag`)

1. **Pass 1 — Separação de Camadas da VDP (Layer Decomposition)**
   - Como o projeto é uma **recompilação estática**, temos acesso direto às camadas separadas antes da composição final:
     - `Layer 0`: Fundo / Céu / Água (Plane B / Backdrop)
     - `Layer 1`: Terreno e Estruturas (Plane A / Tiles)
     - `Layer 2`: Personagens, Inimigos e NPCs (Sprites)
     - `Layer 3`: Efeitos de Magia, Lasers e UI (Emissive Mask)
2. **Pass 2 — Normais 2D Sintéticas & Iluminação Dinâmica (Pixel-Locked Normal Mapping)**
   - Derivação de mapa de normais 2D por luminância/gradiente de borda dos tiles e sprites (ou mapas de normais dedicados por tileset), avaliados na grade de pixels do jogo (*pixel-locked lighting*, marca registrada de *Sea of Stars*).
   - Luz direcional global (sol de Algol, variando conforme planeta: Palma quente, Motavia árido/dourado, Dezoris azul glacial) + luzes pontuais dinâmicas em tochas, terminais futuristas e projéteis de técnicas.
3. **Pass 3 — Sombras Projetadas & Ambient Occlusion Sutil**
   - Sombras suaves sob sprites de personagens/NPCs e oclusão sutil nas junções entre paredes e chão (especialmente transformador nas dungeons 3D de PS1 e cidades de PS2/PS4).
4. **Pass 4 — Emissive Bloom & Reflexos Especulares**
   - Bloom seletivo apenas sobre pixels emissivos (espadas de fóton, técnicas *Foi/Grafoi/Megid*, olhos brilhantes, painéis sci-fi) para brilho cinematográfico sem lavar a imagem.
   - Reflexo especular animado em tiles de água e superfícies metálicas.
5. **Pass 5 — Color Grading Atmosférico por Planeta**
   - LUTs sutis que harmonizam a paleta entre PS1, PS2 e PS4, dando coesão visual de trilogia moderna no Modo Classic.

---

## 3. Filtros Visuais Independentes

Além do Estilo Gráfico, o usuário pode ligar ou desligar independentemente dois filtros de pós-processamento:

1. **Scanlines (`shaders/scanlines.frag`)**
   - Simulação de linhas de varredura CRT com intensidade configurável (`off`, `subtle`, `classic`, `strong`) e compensação de brilho para não escurecer excessivamente a imagem.
2. **Sharpen (`shaders/sharpen.frag`)**
   - Nitidez adaptativa de bordas inspirada em **AMD FidelityFX CAS (Contrast Adaptive Sharpening)** ajustada para pixel art, realçando micro-detalhes e contornos de sprites sem criar halos artificiais.
