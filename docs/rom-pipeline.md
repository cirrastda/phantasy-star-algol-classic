# Pipeline de ROMs e Formatos Suportados

## 1. Princípio Legal (Zero Copyrighted Assets)

O repositório **nunca** armazena ROMs ou assets extraídos. Todo o conteúdo protegido permanece exclusivamente na pasta local `roms/` (listada no `.gitignore`) e os artefatos intermediários ficam em `build/` (também no `.gitignore`).

---

## 2. Formatos Suportados

| Jogo | Plataforma | Extensões Aceitas | Formato Bruto Esperado | Normalização Automática |
| :--- | :--- | :--- | :--- | :--- |
| **Phantasy Star I** | Master System | `.sms` | 512 KiB (524.288 bytes), cabeçalho `TMR SEGA` em `0x7FF0` | Cópia verificada + detecção de região (Export/BR ou Japan/FM) |
| **Phantasy Star II** | Mega Drive | `.bin`, `.md`, `.gen`, `.smd` | 1 MiB (1.048.576 bytes) Big-Endian após normalização | Se `.smd` (512B header + blocos 16 KiB intercalados): remove header e faz **deinterleave** automático |
| **Phantasy Star IV** | Mega Drive | `.bin`, `.md`, `.gen`, `.smd` | 3 MiB (3.145.728 bytes) Big-Endian após normalização | Validação do cabeçalho `SEGA GENESIS` / `SEGA MEGA DRIVE` em `0x100` |

### Arquivos Sidecar Ignorados
Arquivos de save/bateria colocados junto às ROMs (como `.gsv`, `.srm`, `.sav`) são classificados como `ignored_sidecar` e **nunca** quebram o pipeline.

---

## 3. Algoritmo de Deinterleave `.smd` (Super Magic Drive)

ROMs no formato `.smd` possuem:
1. Um cabeçalho de **512 bytes** (bytes `0x08..0x09` frequentemente `0xAA 0xBB`, byte `0x00` indicando quantidade de blocos de 16 KiB).
2. Sequência de blocos de **16.384 bytes** (16 KiB), onde:
   - Os primeiros **8.192 bytes** contêm os bytes **ímpares** (`out[2*i + 1] = block[i]`).
   - Os últimos **8.192 bytes** contêm os bytes **pares** (`out[2*i] = block[8192 + i]`).

O módulo `tools/rom_pipeline/smd_deinterleave.mjs` realiza essa conversão de forma determinística e valida o cabeçalho Mega Drive resultante em `0x100`.

---

## 4. Identificação Flexível (Suporte a ROMs Regionais e Traduzidas)

Ao contrário de ferramentas rígidas que aceitam apenas um único hash SHA-256 americano, o **Phantasy Star Algol Classic** identifica cada jogo combinando:
1. **Assinatura de Hardware**: `TMR SEGA` (SMS) ou `SEGA MEGA DRIVE` / `SEGA GENESIS` (MD).
2. **Título Interno e Product Code**: ex. `PHANTASY STAR 2` (`GM 00005501`), `PHANTASY STAR The end of the millennium` (`GM MK-1307`), e Product Code SMS `0x9500` / tamanho 512 KiB.
3. **Registro de Hashes Conhecidos** (opcional, para metadados extras como suporte a FM YM2413 no PS1 JP ou detecção automática do idioma base da ROM).

Isso permite que ROMs oficiais (JP, US, EU, BR TecToy) e ROMs já traduzidas por fãs sejam ingeridas perfeitamente, e o motor de localização (`pt-BR`, `en-US`, `ja-JP`) aplica o overlay de tradução de forma não-destrutiva quando o idioma escolhido diferir da ROM base.
