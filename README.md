<p align="center">
  <img src="assets/logo.png" alt="" width="72">
</p>

<h1 align="center">Niriun para OBS Studio</h1>

<p align="center">
  <strong>Use seu celular Android como câmera no OBS.</strong><br>
  Envie imagem e áudio por Wi-Fi ou USB e saiba, pela borda colorida no celular, quando sua câmera está no ar.
</p>

<p align="center">
  <a href="https://github.com/leoberbert/nirium-obs-plugin/releases/latest"><img src="https://img.shields.io/github/v/release/leoberbert/nirium-obs-plugin?style=for-the-badge&amp;logo=github&amp;logoColor=white&amp;color=820AD1&amp;label=Baixar%20plugin" alt="Baixar a última versão do plugin para OBS"></a>
  <a href="https://play.google.com/store/apps/details?id=com.niriun.app"><img src="https://img.shields.io/badge/Instalar%20app-Google%20Play-820AD1?style=for-the-badge&logo=googleplay&logoColor=white" alt="Instalar o app Niriun no Android"></a>
  <a href="https://github.com/leoberbert/nirium-obs-plugin/releases"><img src="https://img.shields.io/github/downloads/leoberbert/nirium-obs-plugin/total?style=for-the-badge&amp;color=820AD1&amp;label=Downloads" alt="Total de downloads das releases do plugin"></a>
</p>

<p align="center">
  OBS Studio 32 e 33 · Windows e Linux (64 bits) · <a href="README.en.md">English</a>
</p>

![Capturas reais: o app Niriun mostra AO VIVO no celular e o OBS recebe a mesma imagem na fonte Niriun.](assets/screenshots/niriun-no-obs.webp)

<p align="center"><sub>Interfaces reais do celular e do OBS; cenário de câmera ilustrativo.</sub></p>

## Instalação

Feche o OBS e baixe o pacote para **a forma como você usa o OBS**:

| Seu OBS | Escolha na release |
|---|---|
| Windows instalado | [Instalador `.exe`](docs/INSTALACAO.md#opção-1-instalador-recomendado) |
| Windows portátil | [Pacote `.zip` portátil](docs/INSTALACAO.md#opção-2-pacote-portátil) — as pastas do OBS 32 e 33 são diferentes |
| Linux com Flatpak | [Extensão `.flatpak`](docs/INSTALACAO.md#flatpak-comobsprojectstudio) |
| Linux nativo ou AppImage | [Pacote `.tar.gz`](docs/INSTALACAO.md#pelo-pacote-da-release-sem-compilar) — veja a nota de compatibilidade no guia |

## Primeiros passos

1. **No computador:** instale o plugin e abra o OBS Studio.
2. **No celular:** abra o app Niriun, escolha **OBS Studio** como destino e toque em **Transmitir**. Para usar Wi-Fi, conecte o celular e o computador à mesma rede.
3. **No OBS:** vá em **Fontes → + → Niriun → Criar uma nova fonte**. Selecione o celular em **Dispositivo** e clique em **Ativar**. Quando aparecer **Conectado** e a imagem chegar, clique em **OK**.

<p align="center">
  <a href="docs/PRIMEIROS-PASSOS.md#3-adicione-a-fonte-niriun-no-obs"><img src="assets/screenshots/obs-adicionar.webp" width="720" alt="Janela Adicionar fonte do OBS, com Niriun selecionado e o botão Criar uma nova fonte."></a>
</p>

**[Veja o passo a passo com capturas do celular e do OBS](docs/PRIMEIROS-PASSOS.md)** · [O celular não apareceu?](docs/PRIMEIROS-PASSOS.md#se-o-celular-não-aparecer)

## O que o Niriun faz

- **Adiciona o celular direto à sua cena.** A fonte Niriun recebe vídeo H.264 ou HEVC até 4K e áudio do microfone, sem driver de câmera virtual nem OBS WebSocket.
- **Avisa quem está atrás da câmera.** A borda fica magenta com a fonte no programa e âmbar quando ela está só no preview do Modo Estúdio. Isso é o **tally**: ele sinaliza o estado da fonte no OBS, não se a transmissão já começou na internet.
- **Controla a câmera pelo OBS.** Ajuste zoom, lanterna, espelho e trava de foco/exposição nas propriedades da fonte. É possível manter um celular como microfone global ao trocar de cena.

### Exemplo: uma palestra ao vivo

Use um celular Android como câmera lateral para captar o palestrante enquanto o OBS alterna entre os slides e a imagem do palco. O app captura e envia o sinal; o plugin coloca esse sinal na cena como uma fonte nativa. Quem opera a câmera vê pelo tally quando o enquadramento entrou no programa.

![Diagrama: o app Android envia vídeo e áudio ao plugin Niriun, que os entrega ao OBS como fonte. O plugin devolve tally e controles ao celular. A live sai do OBS para o YouTube.](assets/niriun-evento.svg)

Nesse modo, **é o OBS que inicia a transmissão para o público**. A conexão entre o app e o plugin fica na rede local ou no cabo USB. O YouTube é um exemplo de destino, não um requisito.

## Documentação e suporte

- **Para usar:** [Instalação e requisitos](docs/INSTALACAO.md) · [Guia visual](docs/PRIMEIROS-PASSOS.md) · [Configuração e tally](docs/CONFIGURACAO.md) · [Problemas comuns e logs](docs/PROBLEMAS.md)
- **Para desenvolver:** [Compilar](docs/COMPILAR.md) · [Testes](docs/TESTES.md) · [Protocolo](docs/PROTOCOLO.md) · [CI/CD](docs/ci-cd.md)
- **Para reportar um problema:** abra uma [issue](https://github.com/leoberbert/nirium-obs-plugin/issues) com as versões do sistema, OBS, plugin e app, e inclua o trecho do log que contém `niriun-obs`.

## Origem e licença

O plugin é independente e partiu do [droidcam-obs-plugin](https://github.com/dev47apps/droidcam-obs-plugin) 2.5.1 (`ddfa888`), da Dev47Apps. O histórico mantém os commits originais; o plugin atual usa o protocolo do Niriun e não inclui o MJPEG, o suporte a iOS, a descoberta mDNS nem a janela Qt do original.

Licença [GPL-2.0-or-later](LICENSE). Partes © DEV47APPS e © Hugh Bailey (decodificação FFmpeg do OBS Studio); código novo © Leonardo Berbert. O app Android é um programa separado.
