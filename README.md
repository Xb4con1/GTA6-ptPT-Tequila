# GTA VI em Português de Portugal (pt-PT) para Tequila

Este repositório contém o mod **`GTA6_ptPT.dll`** e os pacotes prontos a usar para jogar **GTA VI (`1.0.2.1`) no PC através do Tequila** (modos **Native** e **Classic**) em **português de Portugal**, sem alterar os ficheiros originais do jogo (`.rpf`) nem os saves.

---

## Download

Escolhe a versão que preferires (basta clicar para descarregar):

- **Pacote pronto a usar — Sem marcas reais** *(nomes fictícios originais do jogo: Snapmatic, Sprunk, Pegassi, Vapid, FIB…)*:
  [GTA6_pt-PT_PC_Tequila_v1.0_sem-marcas.zip](https://github.com/Xb4con1/GTA6-ptPT-Tequila/releases/latest/download/GTA6_pt-PT_PC_Tequila_v1.0_sem-marcas.zip)
- **Pacote pronto a usar — Com marcas reais** *(Instagram, Sprite, Lamborghini, Ford, FBI…)*:
  [GTA6_pt-PT_PC_Tequila_v1.0_com-marcas.zip](https://github.com/Xb4con1/GTA6-ptPT-Tequila/releases/latest/download/GTA6_pt-PT_PC_Tequila_v1.0_com-marcas.zip)
- **Apenas a DLL** *(para quem já tem o ficheiro `override_id.tsv`)*:
  [GTA6_ptPT.dll](https://github.com/Xb4con1/GTA6-ptPT-Tequila/releases/latest/download/GTA6_ptPT.dll)

**Página de Releases:** [Ver todas as versões](https://github.com/Xb4con1/GTA6-ptPT-Tequila/releases/latest)

---

## Como instalar (3 passos simples)

1. **Descarrega** um dos pacotes `.zip` acima (**com** ou **sem** marcas reais).
2. **Abre o Tequila Launcher** → vai ao separador **Mods** → **arrasta o `.zip`** diretamente para a janela (ou clica em **Add files…** e escolhe o `.zip`).
3. **Confirma** que **`GTA6_ptPT.dll`** está ligado e inicia o jogo normalmente.

*(Se preferires instalar manualmente, extrai o `.zip` para dentro da pasta `tequila-win64\mods\` para ficar com `mods\GTA6_ptPT.dll` e `mods\GTA6_ptPT\override_id.tsv`.)*

### Versões do `override_id.tsv` (com ou sem marcas reais)

A `GTA6_ptPT.dll` funciona exatamente da mesma forma com qualquer uma das duas versões:

- **Sem alterações de marcas:** mantém os nomes fictícios originais do jogo (*Snapmatic, Sprunk, Pegassi, Vapid, Declasse, FIB…*).
- **Com marcas reais:** substitui marcas e modelos fictícios por nomes reais (*Snapmatic → Instagram, Sprunk → Sprite, Pegassi → Lamborghini, Vapid → Ford, FIB → FBI…*).

Para alternar entre uma versão e outra, basta substituir o ficheiro `tequila-win64\mods\GTA6_ptPT\override_id.tsv` — não é preciso alterar a DLL.

### Como confirmar que funcionou
Ao abrir o jogo, é criado automaticamente o ficheiro `mods\GTA6_ptPT\GTA6_ptPT.log` com a contagem de textos carregados e a confirmação de que os hooks ficaram ativos.

### Como desativar
No **Tequila Launcher → Mods**, desliga o interruptor de **`GTA6_ptPT.dll`** (ou remove o mod no gestor de mods). Os ficheiros originais do jogo nunca são tocados.

---

## Para programadores (compilar a partir do código-fonte)

A DLL é escrita em C (`src/GTA6_ptPT.c`), não tem dependências externas além das bibliotecas padrão do Windows e interceta apenas `GetTextByHash` (`0x0375D280`) e `FindTextEntryLocked` (`0x00C3F5D0`), mantendo `0x037580D0` e a tecla `F9` livres para outros mods (como o VISE).

### Com Zig (Windows x64)
```powershell
zig cc -target x86_64-windows-gnu -O2 -shared -s -Wall -Wextra src/GTA6_ptPT.c -o GTA6_ptPT.dll -lkernel32
```

### Com MinGW-w64 (GCC)
```powershell
x86_64-w64-mingw32-gcc -O2 -shared -s -Wall -Wextra src/GTA6_ptPT.c -o GTA6_ptPT.dll -lkernel32
```

## Créditos
- **Tradução pt-PT original (`override_id.tsv`, versões com e sem marcas):** **`hfml85`** (Reddit — trabalho original da tradução pt-PT para PS5).
- **Referência de formato TSV e hashes:** [LeonidaID](https://github.com/heryandp/leonida-id-recomp-public) (hax0rnesia).
- **Runtime PC:** [Tequila](https://github.com/recompdev/tequila).
- **Carregador DLL para PC (`GTA6_ptPT.dll`) e revisão pontual pt-PT:** este repositório (`Xb4con1/GTA6-ptPT-Tequila`), com correções pontuais de expressões pt-PT (ex.: *Habitante(s)*, *Ginásio*, *Bilhar*, *Arcada*, *Gelado(s)*, *peões*, *autocarro*, *câmara(s)*, *camião*, *casa de banho*, *pessoal*, *guita*, *volta*, *ahaha*, *fixe*).
