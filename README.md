# GTA6_ptPT — Tradução em Português de Portugal (pt-PT) para Tequila

Mod leve em DLL (Windows x64) que aplica a tradução **pt-PT** do GTA VI (`1.0.2.1`) **em memória**, compatível com **Tequila** (modos **Native** e **Classic**), sem modificar os ficheiros `.rpf` do jogo nem os saves.

## Como funciona

- Carrega diretamente o ficheiro `override_id.tsv` (`0xHASH<TAB>texto`) para uma tabela de hash em memória (`VirtualAlloc`), mantendo o formato exato dos hashes JOAAT da versão `1.0.2.1`.
- Interceta em memória apenas as duas funções de resolução de texto:
  - `GetTextByHash` (`RVA 0x0375D280`)
  - `FindTextEntryLocked` (`RVA 0x00C3F5D0`)
- Deixa `FindTextEntry` (`0x037580D0`) intacto e não interfere com a tecla `F9` nem com outros mods (como o VISE).
- Sem dependências externas além das DLLs padrão do Windows (`KERNEL32.dll` e CRT).

## Estrutura de instalação no Tequila

> Nota: O ficheiro `override_id.tsv` (do pacote de tradução pt-PT) é fornecido à parte pelo utilizador e não está incluído neste repositório.

Coloca os ficheiros na pasta `mods\` do teu Tequila:

```text
tequila-win64\
└── mods\
    ├── GTA6_ptPT.dll
    └── GTA6_ptPT\
        └── override_id.tsv
```

Ou importa um `.zip` com essa estrutura no gestor de **Mods** do Tequila Launcher (**Add files…** / arrastar o ficheiro).

### Como confirmar que está ativo

Ao iniciar o jogo, é criado automaticamente o ficheiro `mods\GTA6_ptPT\GTA6_ptPT.log` com a contagem de entradas TSV carregadas e a confirmação da instalação dos hooks.

## Compilar a partir do código-fonte

### Com Zig (Windows x64)

```powershell
zig cc -target x86_64-windows-gnu -O2 -shared -s -Wall -Wextra src/GTA6_ptPT.c -o GTA6_ptPT.dll -lkernel32
```

### Com MinGW-w64 (GCC)

```powershell
x86_64-w64-mingw32-gcc -O2 -shared -s -Wall -Wextra src/GTA6_ptPT.c -o GTA6_ptPT.dll -lkernel32
```

## Créditos

- Tradução pt-PT: comunidade (ficheiro `override_id.tsv`)
- Referência de hashes/formato TSV: projeto [LeonidaID](https://github.com/heryandp/leonida-id-recomp-public) (hax0rnesia)
- Runtime PC: [Tequila](https://github.com/recompdev/tequila)
