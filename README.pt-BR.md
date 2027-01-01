<div align="center">

<img src="docs/icon/icon_1024.png" alt="Ícone do PokeV-Recomp: um V, metade escarlate e metade violeta" width="160">

# PokeV-Recomp

**Pokémon Scarlet e Pokémon Violet, rodando nativamente no seu PC.**

[![Última versão](https://img.shields.io/github/v/release/didslima/PokeV-Recomp?style=flat-square&color=f5c84c&label=vers%C3%A3o)](../../releases/latest)
[![Plataformas](https://img.shields.io/badge/plataformas-Windows%20%7C%20Linux-2563eb?style=flat-square)](#download)
[![Licença: MIT](https://img.shields.io/badge/licen%C3%A7a-MIT-10b981?style=flat-square)](#licença)

<a href="https://recomplauncher.com/game/pokev-recomp"><picture><source media="(prefers-color-scheme: dark)" srcset="https://recomplauncher.com/assets/press/launcher/badge-light.svg"><img alt="Baixe no RecompLauncher" src="https://recomplauncher.com/assets/press/launcher/badge-dark.svg" height="48"></picture></a>

[English](README.md) · **Português (Brasil)**

[Download](#download) · [Como começar](#como-começar) · [Jogue com amigos](#jogue-com-amigos) · [Relatar um problema](../../issues)

</div>

---

Jogue Pokémon Scarlet ou Violet no PC e escolha como quer explorar Paldea: **Vanilla**, o jogo original, ou **Edição
Completa**, com Pokémon exclusivos das duas versões em uma só aventura. Aproveite o suporte a ultrawide, até 60 fps e
jogue pela internet com amigos. O PokeV-Recomp prepara uma versão para PC a partir da sua cópia do jogo; nenhum emulador
roda enquanto você joga.

> [!IMPORTANT]
> **Você precisa ter a sua própria cópia do jogo.** Não há arquivos da Nintendo aqui nem nos downloads: nada de código do
> jogo, ROMs, arte, música, fontes ou chaves. Tudo é feito no seu PC, a partir do jogo que você tem.

## Destaques

### ✨ Edição Completa: as duas versões em uma aventura
Encontre os Pokémon selvagens exclusivos da outra versão em Paldea, Kitakami e na Blueberry Academy. A Edição Completa
também traz os Pokémon Paradoxo do passado e do futuro para a Área Zero, permite trocar pelas duas armaduras de
Charcadet em Zapapico e adiciona Sprigatito, Fuecoco e Quaxly às Tera Raids. Um só jogo pode ter Armarouge e Ceruledge.

A partir da v0.33.0, ela também traz os Pokémon de Hisui para a natureza de Paldea, coloca os Paradoxos do Disco Índigo
da outra versão, Walking Wake e Iron Leaves nas Tera Raids, e permite conquistar sozinho os lendários do Snacksworth (beta).

A v0.33.0 também adiciona a **Enquete do dia** à tela inicial: vote no seu favorito entre dois Pokémon e veja o que todos
escolheram.

**Não perca um shiny:** a partir da v0.34.0, os Pokémon selvagens shiny podem brilhar, tocar um som e mostrar um aviso. As
três opções ficam desligadas até você ligar, pelo popup da tela inicial, em **Ferramentas > Cheats** ou com **F1**.

Prefere o jogo original? Escolha **Vanilla**. Você pode mudar a opção ou selecionar recursos individuais em
**Aprimoramentos**, na tela inicial. Os Pokémon capturados continuam no seu save se você voltar para Vanilla.

### 🏆 Battle Tower
O Torneio da Academia (Academy Ace Tournament) vira um verdadeiro desafio de fim de jogo. Os oponentes trazem seis Pokémon de nível 100
com golpes, itens e EVs competitivos, sorteados entre **400 sets em quatro divisões**: UU, OU, Ubers e Anything Goes.
Suba da primeira divisão até a última, busque sua maior sequência de vitórias ou adicione seus próprios sets no formato
do Pokémon Showdown.

### 🌍 Union Circle com amigos distantes
Explorem juntos, troquem e batalhem pela internet. Copie um convite, envie para um amigo, e ele cola. Não há conta para
criar nem servidor no meio. *(Beta: [como funciona](#jogue-com-amigos).)*

### 🖥️ Ultrawide, 21:9 e 32:9
Veja mais de Paldea, e não uma imagem esticada. O mundo preenche a tela, e os menus e filmes mantêm a proporção.

### ⚡ 60 fps
O dobro da taxa de quadros original, com câmera, animações e menus ajustados para acompanhar.

### ⏩ Avanço rápido
Rode o jogo a 2x ou 3x. Segure **Tab** ou pressione os dois analógicos do controle ao mesmo tempo.

### E também

- **Gráficos melhores:** resolução maior, DLAA, FSR, XeSS, reflexos na água, oclusão de ambiente, HDR e texturas HD.
- **Editor de Pokémon:** mude golpes, IVs, EVs, natureza, Tera Type e mais, com checagem de legalidade e backups automáticos.
  A partir da v0.32.0, ele também adiciona Pokémon a partir de arquivos de wonder card (`.wc9`) e os remove.
- **Cheats opcionais:** itens, chance de shiny de 1/2048 a 1/64, evoluções por troca ao subir de nível e IVs exatos nas
  Caixas desde o começo do jogo. A partir da v0.32.0, também roupas, por categoria e cor.
- **Mods:** instale pela tela inicial e ligue ou desligue cada um por jogo. O [Pokémon Compass](#pokemon-compass) também
  funciona.
- **Os dois jogos em um lugar só:** Scarlet e Violet lado a lado, com saves separados.
- **Seu controle:** Xbox, PlayStation, Switch Pro e Steam Deck, ou teclado e mouse com as teclas que você escolher.
- **Quatro idiomas** na tela inicial e nas configurações: inglês, português, espanhol e chinês simplificado.

### 💀 Modo Nuzlocke

Escolha ao começar uma nova aventura, e o próprio jogo aplica as regras:

- **Morte permanente:** um Pokémon que desmaia não pode ser revivido. Se o time inteiro morrer, a jornada acaba.
- **Uma captura por área**, e nenhuma segunda captura da mesma família evolutiva. Pokémon shiny são livres.
- **Limite de nível** que sobe conforme você vence Ginásios, Titãs e chefes da Equipe Estrela (Team Star).
- **Batalhas mais difíceis:** modo Set, e nenhum item além das Poké Balls.

A partir da v0.32.0, todas as regras, menos a morte permanente (e o bloqueio do Link Play), podem ser desligadas.

Dá para pular a abertura (numa aventura normal também) e acompanhar a jornada em **F1 > Nuzlocke**. Desmaios na Battle Tower não contam, e o Link Play
fica bloqueado durante a jornada. [Veja todas as regras (em inglês)](docs/NUZLOCKE.md).

## Download

| Sistema | Arquivo |
|---|---|
| **Windows** 10 / 11, 64 bits | [PokeV-Recomp-windows-x64.zip](../../releases/latest/download/PokeV-Recomp-windows-x64.zip) |
| **Linux**, x86-64 | [PokeV-Recomp-linux-x86_64.AppImage](../../releases/latest/download/PokeV-Recomp-linux-x86_64.AppImage) |
| **macOS**, Apple Silicon | [PokeV-Recomp-macos-arm64.dmg](../../releases/download/v0.25.2/PokeV-Recomp-macos-arm64.dmg) (experimental, v0.25.2: [leia isto antes](#macos)) |

Veja as [novidades](../../releases/latest), [todas as versões](../../releases) ou os
[checksums](../../releases/latest/download/SHA256SUMS).

### macOS

O app para Mac é **experimental**: ele abre nos Macs do GitHub, mas ninguém confirmou ainda o jogo rodando em um. Precisa de
Apple Silicon e macOS 15 ou mais novo, e usa Metal nos gráficos. Se você testar, por favor
[conte para nós como foi](../../issues).

O app não é notarizado pela Apple, então o macOS o bloqueia na primeira vez. Tente abrir uma vez, depois vá em **Ajustes do
Sistema > Privacidade e Segurança** e escolha **Abrir Mesmo Assim**. Você também pode
[compilar você mesmo](tools/za/dist-macos.sh).

> [!WARNING]
> **Este projeto está em desenvolvimento.** O jogo é jogável, mas espere alguns bugs, falhas gráficas e travamentos.
> Mantenha backups dos seus saves e, por favor, [conte para nós](../../issues) o que der errado.

## Como começar

**1. Tenha o seu jogo pronto.** Scarlet ou Violet, versão **4.0.0**, em uma destas formas:

| O que você tem | Precisa de chaves? |
|---|---|
| Um arquivo `.nup` com o jogo, a atualização e a DLC (feito com o [NUP](https://github.com/a55uka/nup)) | Não |
| O jogo extraído (pastas `exefs` e `romfs`); vem sem a DLC, veja abaixo | Não |
| O seu dump: o jogo base (`.xci` ou `.nsp`) e a atualização 4.0.0 (`.nsp`) | Sim, o `prod.keys` do seu próprio console |

**2. Abra o PokeV-Recomp.**
- **Windows:** extraia o ZIP em uma pasta com permissão de escrita, como `C:\Games\PokeV-Recomp`, e rode `PokeV-Recomp.exe`.
- **Linux:** torne o AppImage executável e rode. Se ele não abrir, veja o [guia do Linux](docs/linux.md) (em inglês).

**3. Escolha a pasta com o seu jogo e clique em Preparar o jogo.** A primeira preparação leva de 10 a 30 minutos,
dependendo do seu processador. Algumas atualizações futuras precisam refazer parte dela.

**DLC.** Ela é lida do próprio `.nsp`, com o seu `prod.keys`: deixe os dois na pasta que você escolher no passo 3, ou adicione
quando quiser em **Adicionar DLC**, no **Início** ou em **Jogos**. Instalar a DLC em um emulador, ou copiar um save feito com ela, não a adiciona
aqui. Um `.nup` que já tem a DLC não precisa de mais nada.

**Texto em chinês ou coreano com caracteres faltando?** A partir da v0.32.0, **Adicionar Firmware** (**Jogos > Instalações**)
importa as fontes do console a partir do `.zip` de firmware do seu próprio console. Pode pedir o seu `prod.keys`.

**4. Clique em Jogar.** Pressione **F1** a qualquer momento para abrir as configurações.

**O traçado de caminhos opcional para Scarlet** fica no fim de **F1 → Vídeo** no Vulkan.
Escolha **Baixar pacote** para obter as [texturas PBR no Nexus Mods](https://www.nexusmods.com/pokemonscarletandviolet/mods/85).
Use **Abrir pasta** e extraia os arquivos de modo que `textures/hd/pack.txt` fique junto das texturas.
Selecione **Texturas PBR** para verificar a instalação. Quando aparecer **Pronto**, escolha **Realistic PT**
ou **Painted PT**, feche as configurações e reinicie o aplicativo.
[Guia em inglês](docs/RAY-QUERY.md#enable-path-tracing-in-the-video-settings).

**Geração de quadros (2x, experimental)** fica em **F1 > Vídeo**, desligada por padrão. Escolha AMD FSR 3 ou NVIDIA DLSS.
A geração de quadros DLSS exige uma GeForce RTX série 40 ou mais recente compatível e um reinício após a seleção.
Obtenha a biblioteca de modelo no [SDK NVIDIA DLSS](https://github.com/NVIDIA/DLSS/releases).
No Windows, coloque `nvngx_dlssg.dll` ao lado do executável. No Linux x86-64, coloque a versão de
`libnvidia-ngx-dlssg.so.*` na pasta de dados do PokeV-Recomp ou aponte `LARECOMP_DLSS_PATH` para a pasta da biblioteca.
Com Vulkan 1.3, SDR e resolução fixa, insere um quadro intermediário quando há dados válidos de dois quadros consecutivos.
Com a geração ativa, o contador mostra FPS apresentados/renderizados, por exemplo `120/60`. O recurso aumenta a latência e o custo de GPU.
O jogo continua na taxa de simulação selecionada. Abrir o F1 pausa a interpolação.

**Direto no jogo (a partir da v0.28.1).** Para pular a tela inicial, em um atalho ou em outro launcher, abra com `--play scarlet` ou
`--play violet` (Windows: `PokeV-Recomp.exe --play scarlet`). Só com `--play`, abre o último jogo escolhido na tela inicial.

### Vai rodar no meu PC?

| | Mínimo esperado |
|---|---|
| **Sistema** | Windows 10 / 11 64 bits, ou Linux com glibc 2.35 ou mais novo |
| **Processador** | 4 núcleos, com AVX2 (a maioria desde 2013) |
| **Placa de vídeo** | Vulkan 1.3, 4 GB de memória de vídeo |
| **Memória** | 8 GB |
| **Armazenamento** | Cerca de 15 GB livres, SSD recomendado |

São estimativas. Vídeo integrado consegue rodar o jogo em resolução menor: uma Radeon 610M chega a cerca de 27 fps em 50%.

### Atalhos

| Tecla | O que faz |
|---|---|
| **F1** | Configurações |
| **Tab** (segurar), ou os dois analógicos do controle | Avanço rápido |
| **F10** | Painel de desempenho |
| **F11** | Tela cheia |
| **F12** | Captura de tela, salva em `screenshots/` |
| Câmera do jogo | Fotos, salvas em `photos/` |

Você anda com **W A S D** e olha em volta com o mouse. Mude qualquer controle do jogo em **F1 > Controles**.

### Onde instalar cada jogo

Em **Início** ou **Jogos**, use **Escolher origem** para indicar os arquivos de entrada e **Escolher destino** para selecionar uma pasta vazia separada por jogo. Sem alteração, vale o destino padrão.

Em **Jogos**, **Arquivos do jogo** também aceita uma instalação existente do mesmo jogo. Para transferir uma instalação, escolha **Mover cache** e indique a pasta que receberá a nova subpasta `violet` ou `scarlet`. O launcher copia os dados, DLCs, código compilado e cache local, verifica os arquivos e troca de pasta. O original permanece no disco. Saves, configurações e caches compartilhados continuam na pasta de dados.

Se a cópia for interrompida, o original continua ativo. A pasta `.partial` pode ocupar espaço. Escolha outro destino para tentar novamente. **Pasta padrão** restaura o caminho sem mover arquivos.

## Jogue com amigos

O Link Play faz o Union Circle, as trocas e as batalhas por Link funcionarem entre cópias do PokeV-Recomp. Primeiro, cada
pessoa liga a opção em **F1 > Link Play** e inicia o jogo de novo.

| Para hospedar | Para entrar |
|---|---|
| 1. Clique em **Copiar meu convite** e envie para os seus amigos. | 1. Copie o convite do seu amigo. |
| 2. Abra o Union Circle e convide os outros com um Link Code. | 2. Clique em **Colar convite de amigo** e depois em **Jogar**. |
| | 3. Procure o grupo com o mesmo Link Code. |

<details>
<summary><strong>Se os seus amigos não conseguirem conectar, e outros detalhes</strong></summary>

- **Roteador:** o roteador de quem hospeda precisa de UPnP. Se a linha **Roteador** mostrar *sem UPnP*, ligue essa opção
  nas configurações do roteador ou redirecione a porta **47600, TCP e UDP**, para o PC de quem hospeda e
  preencha **Endereço público** (procure na web por "qual é o meu IP" e use o IPv4).
- **Internet móvel:** quem está atrás de CGNAT consegue entrar, mas não hospedar.
- **Privacidade:** o convite contém o endereço de quem hospeda, então envie só para amigos. O tráfego do jogo não é
  criptografado. **Novo convite** cancela os que você enviou antes, depois que o jogo reinicia.
- **Compatibilidade:** não conecta com um Switch nem com emuladores. Scarlet e Violet podem jogar
  juntos, se todos tiverem a v0.26.0 ou mais nova.
- **Relatos:** se algo falhar, [abra uma issue](../../issues) com o `logs/play.log` dos dois jogadores.
- **Configurações avançadas** ficam no `linkplay.ini`, explicadas em [linkplay.h](runtime/services/linkplay.h) (em inglês).

</details>

## Perguntas

<details>
<summary><strong>Isto é um emulador?</strong></summary>

Não. Um emulador traduz o jogo enquanto você joga. O PokeV-Recomp traduz o código uma única vez, na preparação, e cria um
programa para o seu processador.

</details>

<details>
<summary><strong>Posso usar o meu save do Switch?</strong></summary>

Sim, se você o exportou do seu console. Importe em **Jogos > Saves e Backups**, na tela inicial, que também faz backups.
Lá, **Novo jogo** começa do zero e guarda o seu save como backup.

</details>

<details>
<summary><strong>Preciso de um save novo para a Battle Tower?</strong></summary>

Não, mas você precisa ter liberado o Torneio da Academia (Academy Ace Tournament) e levar um time de nível 100. Ligue em
**F1 > Battle Tower** e inicie o jogo de novo. Os outros treinadores não mudam.

</details>

<details>
<summary><strong>Posso capturar os Pokémon da outra versão?</strong></summary>

Sim, a partir da v0.28.0. Escolha **Edição Completa** em **Aprimoramentos**, na tela inicial: os Pokémon selvagens e os Pokémon
Paradoxo da outra versão também aparecem, e dá para trocar pelas duas armaduras do Charcadet. A partir da v0.29.0, Sprigatito,
Fuecoco e Quaxly também estão nas Tera Raids. A partir da v0.33.0, também os Paradoxos do Disco Índigo da outra versão, Walking Wake e Iron Leaves; os Pokémon de
Hisui aparecem na natureza, e os lendários do Snacksworth podem ser conquistados sozinho (beta). **Vanilla** é o jogo original.

</details>

<a name="pokemon-compass"></a>
<details>
<summary><strong>Posso jogar o Pokémon Compass?</strong></summary>

Sim, a partir da v0.26.0. Baixe o arquivo **Standalone 2.1.1.1** na
[página do mod](https://www.nexusmods.com/pokemonscarletandviolet/mods/21), adicione em **Ferramentas > Mods** (na tela inicial) e
clique em Jogar. O Compass precisa de um **save novo**: clique em **Novo jogo** em **Jogos > Saves e Backups**, que guarda o seu como backup. Com um save criado sem
o Compass, o jogo mostra "Unable to load save", mas o save não está danificado. Ele só foi testado no Violet, no Linux.
[Mais sobre o Compass (em inglês)](docs/COMPASS.md).

Outros mods que alteram o código do jogo (`exefs`) ainda não funcionam.

</details>

<details>
<summary><strong>Por que o avanço rápido não chega a 2x?</strong></summary>

Ele precisa de um PC que alcance 60 fps no jogo. A 30 fps, o 2x chega a cerca de 1,5x. Ele também desliga enquanto você
joga com outras pessoas.

</details>

<details>
<summary><strong>Onde ficam os meus arquivos no Linux?</strong></summary>

Em `~/.local/share/pokev-recomp`: arquivos do jogo, saves e configurações.

</details>

---

# Detalhes técnicos

## Como funciona

1. **Recompilação.** Na preparação, o gerador em [tools/](tools/) traduz o código ARM64 do jogo para C, e um compilador
   incluído no pacote o compila para x86-64 no seu PC.
2. **Runtime.** O [runtime/](runtime/) substitui o sistema operacional do Switch: threads, memória, arquivos, áudio,
   controles e rede.
3. **Gráficos.** A API gráfica do Switch, NVN, é implementada sobre Vulkan (Metal no macOS). Os shaders Maxwell do jogo
   também são traduzidos.

Os dois jogos compartilham cerca de 99,9% das partes compiladas, então preparar o segundo é muito mais rápido.

## Versões suportadas

| Jogo | Versão | Title ID | Build ID do `main` |
|---|---|---|---|
| **Pokémon Scarlet** | 4.0.0 (v786432) | `0100A3D008C5C000` | `421C5411B487EB4D` |
| **Pokémon Violet** | 4.0.0 (v786432) | `01008F6008C5E000` | `709BFD6611529864` |

A preparação confere o build ID e recusa outras versões e outros jogos.

## Problemas conhecidos

- A taxa de quadros pode cair no mundo aberto, e o jogo pode engasgar na primeira vez que um efeito aparece.
- Em uma RX 9070 XT com Linux, alguns pontos nas rochas e no chão ficam claros demais
  ([#191](../../issues/191)).
- A foto de perfil na tela de matrícula da academia aparece achatada.
- A maior parte dos testes até agora foi feita com Pokémon Violet. Relatos de quem joga Scarlet ajudam muito.

As [notas de cada versão](docs/releases) (em inglês) dizem o que foi e o que não foi testado. O diário completo de
desenvolvimento está em [HISTORICO_CORRECOES_E_DESENVOLVIMENTO.md](HISTORICO_CORRECOES_E_DESENVOLVIMENTO.md).

## Compilação e documentação

Os guias estão em inglês.

| Guia | Sobre |
|---|---|
| [Compilar no Windows](docs/BUILD-windows.md) | Ferramentas, compilação e empacotamento |
| [Compilar no macOS](tools/za/dist-macos.sh) | O script que gera o app e o `.dmg`; o que ele precisa está no começo |
| [Linux](docs/linux.md) | Rodar o AppImage e compilar do código-fonte |
| [Diagnóstico de travamentos](docs/CRASH-DIAGNOSTICS.md) | Como ler um relatório de travamento |
| [Pokémon Compass](docs/COMPASS.md) | Como instalar o mod e como o código dele roda aqui |
| [Texturas HD](docs/HD-TEXTURES.md) | Como o pacote de texturas é feito no seu PC |
| [Como contribuir](CONTRIBUTING.md) | Regras, organização do projeto e testes |

## Como contribuir

Relatos de bugs, testes em hardware diferente, traduções e código são bem-vindos. No relato, inclua o seu sistema, a placa
de vídeo, o que aconteceu e o `logs/play.log`. Nunca anexe arquivos do jogo. Leia o [CONTRIBUTING.md](CONTRIBUTING.md)
antes de abrir um pull request.

## Contribuidores

Obrigado a todos que enviaram correções, testaram ou relataram um problema.

<details>
<summary><strong>Quem trabalhou no PokeV-Recomp</strong></summary>

- **[didslima](https://github.com/didslima)**: responsável pelo projeto. Ultrawide, Linux, tela inicial, atualizadores e
  testes automáticos ([pull requests](../../pulls?q=is%3Apr+author%3Adidslima)).
- **[Atterax](https://github.com/Atterax)**: correções gráficas, 60 fps, DLAA, reflexos na água e desempenho
  ([pull requests](../../pulls?q=is%3Apr+author%3AAtterax)).
- **[fabioschmidt01](https://github.com/fabioschmidt01)**: começou este port, com ajustes para Intel Arc e o XeSS.
- **Zacharias Xenakis**: preparação por `.nup` e RecompLauncher.
- **Primož Ocepek**: reflexos na água.
- **AzleKayn** e [todas as outras pessoas que contribuíram](../../graphs/contributors).

</details>

## Créditos e agradecimentos

<details>
<summary><strong>Projetos em que este se baseia</strong></summary>

- **[LAS Recomp](https://github.com/peiikai/LASRecomp)**, de Peiikai: o recompilador, o runtime e o tradutor de shaders.
- **[PokeZ-ARecomp](https://github.com/Hexveil404/PokeZ-ARecomp)**, de Hexveil404: serviços do sistema e suporte ao motor
  dos jogos Pokémon.
- **[pokopia-native](https://github.com/xFractals/pokopia-native)**: o módulo cooperativo por trás do Link Play, na versão
  incluída pelo [Recompia](https://github.com/Dittobyte/Recompia).
- **Ryujinx**: referência de como o kernel e a GPU do Switch se comportam.
- **[PKG Traduções](https://pkgtraducoes.com.br/)**: o mod de tradução para português do Brasil, distribuído por eles.
- **Bibliotecas de código aberto**: listadas em [Licença](#licença).

</details>

## Licença

O código do próprio PokeV-Recomp está sob a [licença MIT](LICENSE): você pode usar, modificar e compartilhar, desde que
mantenha o aviso de copyright. Essa licença não cobre os jogos nem os componentes abaixo, que mantêm as suas.

| Componente | Licença |
|---|---|
| `zaimport`, o programa auxiliar de saves e arquivos do jogo, com [PKHeX.Core](https://github.com/kwsch/PKHeX) ([código](tools/zaimport)) | GPL v3 ou posterior |
| `zaprompts` e `zahd`, os auxiliares de ícones de botão e texturas HD, com [ooz](https://github.com/powzix/ooz) ([código](tools/za), [ooz](third_party/ooz)) | GPL v3 ou posterior |
| [FFmpeg](https://ffmpeg.org) | LGPL |
| [Intel XeSS](third_party/xess) | [Intel Simplified Software License](third_party/xess/LICENSE.txt) (só binário) |
| [AMD FSR 2](third_party/fsr2), [FidelityFX FSR 3](third_party/FidelityFX), [Dear ImGui](third_party/imgui), [SMAA](third_party/smaa), [pokopia-coop](third_party/pokopia-coop), [partes do Ryujinx](third_party/ryujinx) | MIT ou similar, em cada pasta |
| [Fontes](third_party/fonts): Baloo 2, BIZ UDPGothic, Noto Sans SC, DejaVu | SIL OFL 1.1; a DejaVu tem a sua própria |

Os auxiliares GPL são programas separados que a tela inicial executa. O código completo deles está neste repositório. As
versões publicadas também usam SDL3, Vulkan Memory Allocator, Shaderc, XeGTAO e LibHac. As ferramentas de texturas HD estão
listadas em [HD-TEXTURES.md](docs/HD-TEXTURES.md).

## Aviso legal

O PokeV-Recomp é um projeto não oficial, feito por fãs. Ele **não** é afiliado, endossado nem patrocinado por Nintendo,
Game Freak, Creatures Inc. ou The Pokémon Company. *Pokémon*, *Pokémon Scarlet* e *Pokémon Violet* são marcas de seus
respectivos donos.

Este repositório e suas versões publicadas **não contêm arquivos protegidos por direitos autorais dos jogos ou do
console**: nada de código, ROMs, texturas, modelos, música, fontes ou chaves de criptografia. Por favor, não peça nem
compartilhe esses arquivos aqui. Os arquivos criados na preparação vêm da sua cópia do jogo e são só para o seu uso: não os
distribua.

O software é fornecido como está, sem garantia de qualquer tipo.
