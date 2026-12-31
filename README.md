# PresetCerto

Ferramenta para calcular o desempenho esperado em alguns games e sugerir as melhores configurações gráficas para o seu PC.

![PresetCerto no tema Dark: dados do PC à esquerda e, à direita, o jogo escolhido com preset, upscaling, texturas e FPS estimado](assets/screenshots/tema-dark.png)

**[Baixar o PresetCerto](https://github.com/caioz7/preset-certo/releases/latest)** · [Novidades](CHANGELOG.md)

## Como baixar e abrir

1. Abra a [página da versão mais recente](https://github.com/caioz7/preset-certo/releases/latest) e baixe o `PresetCerto.exe`.
2. Dê dois cliques no arquivo. Não precisa instalar.
3. Espere a leitura do PC terminar. O app abre com os seus dados preenchidos.

**Se o Windows mostrar um aviso azul (SmartScreen):** clique em **Mais informações** e depois em **Executar assim mesmo**. O aviso pode aparecer porque o programa não tem assinatura digital. Baixe sempre pelo endereço acima, nunca de outros sites.

## Como usar

1. Confira os dados em **Seu PC**. Marque ou desmarque à mão **G-SYNC / FreeSync** e **Resizable BAR**, que o app não detecta.
2. Escolha um jogo. Os instalados aparecem primeiro; os outros estão na busca e em **Ver mais**.
3. Escolha o objetivo:

| Objetivo | Para quem quer |
|---|---|
| **Competitivo** | Mais FPS, com gráficos mais leves. A meta acompanha os Hz do seu monitor, até 240 |
| **Equilibrado** | Boa imagem com jogo fluido |
| **Qualidade** | A melhor imagem, aceitando menos FPS |

4. Copie os valores sugeridos para o menu do jogo.

Para cada jogo, o app mostra:

- o preset, o upscaling (DLSS, FSR ou XeSS), as texturas e o FPS estimado;
- o que limita o seu PC: placa de vídeo, processador ou memória da placa (VRAM);
- a lista de opções para ajustar no jogo, no painel da placa de vídeo e no Windows.

São 42 jogos com sugestões próprias. Para os demais, há três perfis gerais: competitivo, pesado e leve.

![Lista de jogos com as capas e os instalados no PC em primeiro lugar](assets/screenshots/lista-de-jogos.png)

### Onde ajustar

Não sabe onde fica uma opção da placa de vídeo ou do Windows? Clique no **i** ao lado dela para ver o caminho.

![Balão "Onde ajustar" com o caminho de uma opção no painel da placa de vídeo](assets/screenshots/onde-ajustar.png)

### Compartilhar

O botão **Compartilhar** cria uma imagem com o jogo, a configuração sugerida e as peças do seu PC, nas cores do tema em uso. Você pode copiar ou salvar a imagem; o app não publica nada sozinho.

Ele só funciona com o PC lido pelo app. Se você mudar uma peça à mão, o botão fica desativado até o valor lido voltar.

![Imagem gerada pelo botão Compartilhar, com o FPS estimado, a configuração sugerida e as peças do PC](assets/screenshots/compartilhar.png)

## Temas

São cinco temas, escolhidos no topo da janela. O Dark é o da primeira imagem.

| Light | Cyber |
|---|---|
| ![Tema Light: fundo claro com detalhes em roxo](assets/screenshots/tema-light.png) | ![Tema Cyber: fundo escuro com neon rosa e ciano](assets/screenshots/tema-cyber.png) |
| **Midnight** | **Garden** |
| ![Tema Midnight: quase preto com vermelho-sangue](assets/screenshots/tema-midnight.png) | ![Tema Garden: verde-escuro com folhagem e madeira](assets/screenshots/tema-garden.png) |

> As imagens desta página usam um PC de exemplo. No seu, os valores serão outros.

## O que saber antes de confiar nos números

- **O FPS é uma estimativa.** O app não roda um teste no seu PC. Alguns jogos têm como base testes medidos em placas populares; outros usam estimativas de terceiros, com margem de erro maior. Veja as **Notas do jogo** e confirme com um contador de FPS.
- **Notebooks variam mais.** O FPS depende da potência que o fabricante libera para a placa e de o carregador estar ligado.
- **Nem toda peça está na lista.** Processadores de notebook, por exemplo, ainda não estão. O app avisa e você escolhe a peça mais parecida, mas nesse caso o botão Compartilhar não funciona.
- **Alguns jogos instalados podem não aparecer.** O app procura jogos da Steam, Epic Games e GOG, além das pastas padrão da EA e do Xbox. Da Battle.net, só procura Diablo IV e Call of Duty. Jogos da Riot (como VALORANT) e da Ubisoft Connect não são detectados. Se o jogo estiver na lista, você pode escolhê-lo mesmo assim.

## Requisitos

- Windows 11 ou Windows 10 (versão 1903 ou mais nova), 64 bits.
- Microsoft Edge WebView2, que já vem no Windows 11 e no Windows 10 atualizado. Se faltar, o app oferece abrir a página oficial para instalar.
- Internet só para as capas e as fontes. Sem ela, o app funciona com as iniciais dos jogos e as fontes do Windows.

## Privacidade

- O app só lê o PC: não pede permissão de administrador e não muda configurações do Windows nem dos jogos.
- Os dados do seu PC e a lista de jogos instalados não são enviados a ninguém. Ficam só no seu computador.
- As fontes vêm do Google Fonts. As capas vêm da Steam, da Epic Games (Fortnite) e da Riot Games (VALORANT). Como em qualquer site, esses servidores veem o seu endereço IP e o que foi pedido, como a capa de um jogo.
- O WebView2, da Microsoft, pode fazer conexões próprias, como as de atualização.

## Como remover

1. Feche o app e apague o `PresetCerto.exe`.
2. Aperte **Win + R**, cole `%LOCALAPPDATA%`, dê Enter e apague a pasta `PresetCerto`. Nela ficam o tema e as suas escolhas.
3. Faça o mesmo com `%TEMP%`, onde fica a última leitura do PC.

## Licença

Uso livre e gratuito, sob a [licença MIT](LICENSE). As capas e os nomes dos jogos pertencem aos respectivos donos. Veja também os [componentes de terceiros](THIRD_PARTY.md).
