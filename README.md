<p align="center">
  <img src="assets/logo.png" alt="Niriun" width="96">
</p>

<h1 align="center">Niriun para OBS Studio</h1>

<p align="center">
  <strong>O celular vira câmera do OBS, e o OBS avisa o celular quando ele está no ar.</strong><br>
  Plugin para OBS Studio que recebe vídeo e áudio do app <a href="https://play.google.com/store/apps/details?id=com.niriun.app">Niriun</a> pela rede Wi-Fi ou por cabo USB, sem programa extra no computador.
</p>

<p align="center">
  <a href="https://github.com/leoberbert/nirium-obs-plugin/releases/latest"><img src="https://img.shields.io/github/v/release/leoberbert/nirium-obs-plugin?style=for-the-badge&logo=github&color=820AD1&label=Baixar" alt="Baixar a última versão"></a>
  <a href="https://github.com/leoberbert/nirium-obs-plugin/actions/workflows/ci.yml"><img src="https://img.shields.io/github/actions/workflow/status/leoberbert/nirium-obs-plugin/ci.yml?style=for-the-badge&logo=githubactions&logoColor=white&label=CI" alt="CI"></a>
  <img src="https://img.shields.io/badge/OBS%20Studio-32%20%7C%2033-302E31?style=for-the-badge&logo=obsstudio&logoColor=white" alt="OBS Studio 32 e 33">
  <a href="LICENSE"><img src="https://img.shields.io/badge/licen%C3%A7a-GPL--2.0--or--later-green?style=for-the-badge" alt="Licença GPL"></a>
</p>

<p align="center">
  <a href="https://github.com/leoberbert/nirium-obs-plugin/releases/latest"><strong>Baixar</strong></a> ·
  <a href="docs/INSTALACAO.md">Instalação</a> ·
  <a href="#primeiros-passos">Primeiros passos</a> ·
  <a href="#documentação">Documentação</a> ·
  <a href="https://github.com/leoberbert/nirium-obs-plugin/issues">Reportar problema</a> ·
  <a href="README.en.md">English</a>
</p>

<p align="center">
  <img src="assets/screenshots/obs-janela.png" alt="Propriedades da fonte Niriun no OBS Studio, conectada a um celular" width="90%">
</p>

## Em resumo

| | |
|---|---|
| **Celular como câmera** | H.264 ou HEVC até 4K, com áudio Opus do microfone |
| **Tally de verdade** | Borda **magenta** no celular quando a fonte está no ar e **âmbar** no preview |
| **Wi-Fi ou USB** | Descoberta automática na rede, `adb` para cabo, ou IP manual |
| **Controles remotos** | Câmera, zoom, lanterna, espelho e travar foco, direto nas propriedades da fonte |
| **Nada a mais no PC** | Sem cliente do Iriun, sem driver de câmera virtual, sem OBS WebSocket |
| **Livre** | GPL-2.0-or-later |

```
celular (app Niriun) ──── Wi-Fi ou USB ────►  OBS + plugin Niriun
   câmera + microfone      H.264/HEVC + Opus     decodifica e mostra a fonte
   borda do tally     ◄──── tally (NO AR) ─────  sabe se a fonte está no programa
```

<table>
<tr>
<td width="30%" align="center" valign="top">
  <img src="assets/screenshots/celular-tally-recorte.png" alt="App Niriun com a borda de tally no celular" width="100%">
</td>
<td valign="top">

### Tally no celular

Quando a fonte entra no programa, a borda do celular acende em **magenta** e o app mostra `AO VIVO`. No preview do Modo Estúdio, a borda fica **âmbar**. Quem está atrás da câmera sabe na hora se está no ar, sem olhar para o computador.

Ao parar a transmissão, o app pede confirmação dupla se a câmera estiver no ar.

</td>
</tr>
</table>

## Instalação

Baixe da [última release](https://github.com/leoberbert/nirium-obs-plugin/releases/latest) o arquivo do seu sistema e feche o OBS antes de instalar:

| Seu OBS | Arquivo da release | Como instalar |
|---|---|---|
| **Windows** | `…windows-x64-setup.exe` | Execute e avance. Acha o OBS 32 ou 33 sozinho |
| **Linux, Flatpak** | `…obs-flatpak.flatpak` | `flatpak install --user <arquivo>` |
| **Linux, OBS do sistema ou AppImage** | `…linux-x64.tar.gz` | Descompacte e rode `scripts/install-linux.sh` |
| **Windows portátil** | `…windows-x64-portable.zip` | Copie as pastas para o OBS |

Requer OBS Studio **32.x ou 33.x** e o app Niriun no celular Android. Todos os passos, o formato de pastas do OBS 33, o Flatpak, o OBS portátil e a remoção estão em **[docs/INSTALACAO.md](docs/INSTALACAO.md)**.

Para conferir: no OBS, **Fontes → +** deve listar **Niriun**.

## Primeiros passos

1. **No celular:** abra o Niriun e toque em **Iniciar**.
2. **No OBS:** **Fontes → + → Niriun** e dê um nome.

   <img src="assets/screenshots/obs-adicionar-recorte.png" alt="Adicionando a fonte Niriun no OBS Studio" width="60%">

3. Em **Dispositivo**, escolha o celular:
   - ele aparece sozinho se estiver na mesma rede Wi-Fi (`Nome [WiFi] (192.168.x.x)`);
   - por cabo, escolha a entrada `[USB]` (ative a depuração USB no celular);
   - se não aparecer, clique em **Atualizar lista**, ou escolha **Usar IP do WiFi** e digite o endereço mostrado em *Detalhes* no app.
4. Clique em **Ativar**. A imagem aparece em alguns segundos.
5. Coloque a fonte em uma cena e acompanhe a borda do celular mudar: magenta no ar, âmbar no preview.

Resolução, codec, microfone global, matriz de cor e controles da câmera estão em [docs/CONFIGURACAO.md](docs/CONFIGURACAO.md).

## Documentação

| Guia | Conteúdo |
|---|---|
| [Instalação](docs/INSTALACAO.md) | Windows, Linux, Flatpak, OBS 32 e 33, OBS portátil, requisitos |
| [Configuração](docs/CONFIGURACAO.md) | Propriedades da fonte, microfone global, descoberta do celular, tally |
| [Problemas comuns](docs/PROBLEMAS.md) | Sintomas, logs e como reportar |
| [Compilar](docs/COMPILAR.md) | Build no Windows e no Linux, instalador, release |
| [Testes](docs/TESTES.md) | Testes do protocolo, simulador de celular e ponta a ponta |
| [Protocolo](docs/PROTOCOLO.md) | Mensagens e portas usadas entre o plugin e o app |
| [CI/CD](docs/ci-cd.md) | Workflows do GitHub Actions |

## Suporte

Encontrou um problema ou tem uma sugestão? Abra uma [issue](https://github.com/leoberbert/nirium-obs-plugin/issues) com o sistema operacional, a versão do OBS Studio, a do plugin e a do app Niriun, e o trecho do log do OBS com `niriun-obs`.

Se o Niriun faz parte da sua produção, uma estrela no repositório ajuda outros criadores a encontrá-lo.

## Origem e licença

O código partiu do [droidcam-obs-plugin](https://github.com/dev47apps/droidcam-obs-plugin) (GPL-2.0-or-later), da Dev47Apps, versão 2.5.1 (commit `ddfa888`). Este repositório é **independente**: não é um fork do GitHub e não acompanha o original, mas o histórico ainda contém os commits dele. O protocolo do DroidCam foi trocado pelo do Niriun, e foram removidos o MJPEG, o iOS, o navegador mDNS e a janela Qt.

Licença **GPL-2.0-or-later**, como o original (veja [LICENSE](LICENSE)). Partes © DEV47APPS e © Hugh Bailey (decodificação FFmpeg do OBS Studio); código novo © Leonardo Berbert. O app Niriun é outro programa que conversa com o plugin pela rede. Fotos das capturas de tela: Unsplash (Jonathan Ikemura, CHRSNDRSN, Christian Harb), licença Unsplash.
