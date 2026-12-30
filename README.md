# PresetCerto

Versão atual: **0.1** ([novidades](CHANGELOG.md))

Ferramenta para calcular o desempenho esperado em alguns games e sugerir as melhores configurações gráficas para o seu PC.

Abra o `PresetCerto.exe`: ele lê o seu PC, encontra os jogos instalados e mostra, para cada jogo, o preset, o upscaling, as texturas e o FPS estimado em três objetivos (Competitivo, Equilibrado e Qualidade).

## Como funciona

1. O programa lê processador, memória, placa de vídeo, tela, discos e jogos instalados.
2. A leitura fica em `%TEMP%\PresetCerto\scan.json` e é refeita a cada abertura. Se uma leitura falhar, vale a última que deu certo.
3. O app abre em uma janela própria, já com os dados do seu PC. Tema, objetivo e jogo escolhidos ficam guardados em `%LOCALAPPDATA%\PresetCerto`.

O programa não detecta G-SYNC/FreeSync nem Resizable BAR: confira essas duas caixas. Jogos fora das pastas padrão da EA, do Xbox e do Battle.net podem não aparecer.

**O FPS é uma estimativa.** Parte dos jogos foi calibrada com testes medidos em placas populares (RTX 4060, 3060, 4050 de notebook, 4070, 5070 e RX 7600); os outros usam estimativas de terceiros. As notas de cada jogo informam isso.

## Requisitos

- Windows 10 (versão 1903 ou mais nova) ou Windows 11, 64 bits.
- Microsoft Edge WebView2, que já vem no Windows 11 e no Windows 10 atualizado.

## Privacidade

- Só lê o PC: não pede administrador e não altera configurações.
- A leitura não é enviada para lugar nenhum. A janela só acessa a internet para baixar as fontes do Google Fonts; sem internet, usa as fontes do Windows.
- O `.exe` não é assinado, então o SmartScreen pode avisar na primeira vez.

## Compilar

Precisa do Python 3 (usado para baixar o compilador Zig). Na primeira vez:

```powershell
powershell -ExecutionPolicy Bypass -File build.ps1 -Preparar
```

Depois:

```powershell
powershell -ExecutionPolicy Bypass -File build.ps1
```

O resultado é um arquivo só: `dist\PresetCerto.exe`.

## Versão no navegador

`app/index.html` também funciona sozinho. Para usar os dados do seu PC nele, gere o arquivo e clique em **Importar scan**:

```powershell
.\dist\PresetCerto.exe --scan scan.json
```

## Pastas

| Caminho | O que é |
|---|---|
| `app/index.html` | O app: jogos, cálculo e visual |
| `src/main.c` | Janela, cache e WebView2 |
| `src/scan.c` | Leitura do hardware e dos jogos |
| `src/app.rc` | Ícone, versão e arquivos embutidos no `.exe` |
| `src/splash.png`, `src/app.ico` | Imagem de abertura e ícone |
| `build.ps1` | Baixa as ferramentas e compila |

Licenças: veja `LICENSE` e `THIRD_PARTY.md`.
