# ROM Translation Overlays (`locales/rom_overlays/`)

Este diretório armazena as tabelas de tradução não-destrutiva aplicadas em tempo de execução sobre qualquer ROM fornecida pelo usuário (`pt-BR`, `en-US`, `ja-JP`).

## Estrutura Prevista

```text
locales/rom_overlays/
├── ps1/
│   ├── pt-BR.json
│   ├── en-US.json
│   └── ja-JP.json
├── ps2/
│   ├── pt-BR.json
│   ├── en-US.json
│   └── ja-JP.json
└── ps4/
    ├── pt-BR.json
    ├── en-US.json
    └── ja-JP.json
```

## Formato de Cada Tabela

```json
{
  "gameId": "ps1",
  "language": "pt-BR",
  "fontProfile": "latin_extended_8x8",
  "strings": {
    "0x0001": "Alis",
    "0x0002": "Myau"
  }
}
```

O runtime intercepta a leitura de strings por ID/ponteiro no hook de texto do jogo recompilado e substitui a saída sem alterar os bytes da ROM original em disco.
