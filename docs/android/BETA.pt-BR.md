# PokeV-Recomp para Android: beta fechado (0.1.0-beta1)

Versão de teste. Só foi testada em um **Pixel 8 Pro**; em outros celulares pode não abrir ou ter falhas gráficas.

O jogo não vem no kit. Você gera o código do jogo, no seu PC, a partir da **sua própria cópia**. O arquivo gerado
(`lasgame.so`) contém código do jogo: **não compartilhe** com ninguém.

## O que você precisa

- PC com **Linux** (ou Windows, veja abaixo), `podman`, `adb` e `unzip`, com cerca de 10 GB livres em disco.
- **8 GB de RAM livres** durante a compilação (16 GB de RAM ou mais no PC). Feche jogos e programas pesados antes:
  se a memória acabar, o sistema encerra a compilação.
- Pokémon Violet ou Scarlet **4.0.0**, já importado no PokeV-Recomp do PC. A pasta de dados dele tem `exefs/` e
  `romfs.bin`.
- Celular ARM64 com Android 11 ou mais novo, cerca de 11 GB livres, e a **depuração USB** ligada (Configurações >
  Sobre o telefone > toque 7 vezes em "Número da versão"; depois Opções do desenvolvedor > Depuração USB).

## Instalação

1. Descompacte o kit e abra um terminal na pasta dele.
2. Conecte o celular pelo cabo e aceite o aviso de depuração na tela.
3. Rode, trocando o caminho pela sua pasta:

       tools/android/prepare_beta.sh /caminho/da/pasta/do/jogo

A primeira vez demora: baixa as ferramentas de compilação (alguns GB), compila o jogo (uns 7 minutos em um
processador de 16 threads; mais em PCs menores) e copia ~10 GB para o celular. Se parar no meio, rode de novo: o que já foi feito é aproveitado.

## No Windows (WSL2)

Ainda não testado em um Windows de verdade: se algo falhar, mande a saída inteira do terminal.

Precisa de Windows 10 ou 11 e, de preferência, 16 GB de RAM ou mais.

1. No PowerShell como administrador: `wsl --install -d Ubuntu`. Reinicie e crie o usuário do Ubuntu.
2. Baixe o [platform-tools do Google](https://developer.android.com/tools/releases/platform-tools), descompacte em
   `C:\platform-tools` e adicione essa pasta à variável **Path** do Windows. O celular é acessado por ele: não instale
   o `adb` dentro do Ubuntu.
3. Só com 16 GB de RAM ou menos: o WSL usa metade da RAM por padrão. Crie o arquivo `C:\Users\SEU_USUARIO\.wslconfig`
   com as linhas abaixo e rode `wsl --shutdown` no PowerShell.

       [wsl2]
       memory=12GB
       swap=8GB

4. No Ubuntu: `sudo apt update && sudo apt install -y podman unzip`
5. Ainda no Ubuntu, copie o kit para dentro dele e descompacte (os discos do Windows aparecem em `/mnt/c`):

       cp /mnt/c/Users/SEU_USUARIO/Downloads/PokeV-Recomp-*-android-kit.zip ~
       cd ~ && unzip PokeV-Recomp-*-android-kit.zip && cd PokeV-Recomp-*-android-kit

6. Conecte o celular, aceite o aviso de depuração e rode, apontando para a pasta do jogo no Windows (a que tem
   `exefs` e `romfs.bin`; no PokeV-Recomp do PC, o botão **Game Folder** mostra qual é):

       tools/android/prepare_beta.sh "/mnt/c/caminho/da/pasta/do/jogo"

## Jogando

- Toque em **Play**. A primeira abertura e a primeira vez em cada lugar podem travar um pouco (shaders).
- O botão redondo sem letra, no alto e ao centro, abre o menu. Em **Vídeo > Predefinição de qualidade**, escolha
  **Mobile**.
- O analógico esquerdo é fixo. Para girar a câmera, arraste o dedo no lado direito da tela.
- Ao sair do app (botão Início ou tela apagada), o jogo pausa.

## Limitações conhecidas

- Entre 20 e 30 fps no Pixel 8 Pro.
- O celular esquenta bastante e reduz o desempenho com o calor.
- Alguns botões na tela cobrem partes dos menus de batalha.
- Sem teste: controle físico, mods, DLC, sessões longas e outros celulares.

## Seu save

O script nunca mexe no save do celular. Salve dentro do jogo com frequência.

**Desinstalar o app apaga o save e os ~10 GB copiados.** Antes, copie o save para o PC:

    adb pull /storage/emulated/0/Android/data/com.pokevrecomp.android/files/save save-do-celular

## Se der problema

Mande: modelo do celular, o que você estava fazendo, um print e a pasta de logs:

    adb pull /storage/emulated/0/Android/data/com.pokevrecomp.android/files/logs logs-pokev
