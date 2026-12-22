# Problemas comuns

| Sintoma | O que fazer |
|---|---|
| **Niriun** não aparece em *Fontes* | Confirme que o OBS é 64 bits, versão 32.x ou 33.x, e procure `niriun-obs` no log do OBS (**Ajuda → Arquivos de log → Ver log atual**) |
| Log diz `libavcodec major version ... does not match` | O OBS usa outro FFmpeg: [compile o plugin](COMPILAR.md) contra a sua versão do OBS |
| O celular não aparece na lista | Mesma rede Wi-Fi? Clique em **Atualizar lista**; permita o OBS no firewall (redes privadas; no Linux, UDP 4698); ou use **IP do WiFi** |
| Fica em "Procurando o celular..." | No app escolha **OBS Studio** como destino e toque em **Transmitir**. Outro OBS pode estar conectado: o celular aceita um cliente por vez. Veja o [guia visual](PRIMEIROS-PASSOS.md#2-prepare-a-câmera-no-celular). |
| Entrada `[USB]` não aparece | Ative a depuração USB, aceite a chave no celular e confira `adb devices` (no Flatpak o USB não está disponível) |
| Cores diferentes da câmera | Troque a **Matriz de cor** para Rec. 601 ou Rec. 709 |
| HEVC reconecta sem parar | O codificador do celular recusou o HEVC: use H.264 |
| O tally não acende no celular | Use a versão atual do app e confira **Enviar tally ao celular** |

## Diagnóstico e logs

O plugin escreve no log do OBS com o prefixo `[niriun-obs]`:

| Sistema | Pasta dos logs |
|---|---|
| Windows | `%APPDATA%\obs-studio\logs\` (ou **Ajuda → Arquivos de log**) |
| Linux | `~/.config/obs-studio/logs/` |
| Flatpak | `~/.var/app/com.obsproject.Studio/config/obs-studio/logs/` |
| OBS portátil | `<pasta do OBS>\config\obs-studio\logs\` |

## Reportar um problema

Abra uma [issue](https://github.com/leoberbert/nirium-obs-plugin/issues) e informe:

- sistema operacional (e se o OBS é instalado, portátil ou Flatpak);
- versão do OBS Studio, do plugin (linha `module loaded, version ...` do log) e do app Niriun;
- o trecho do log com `niriun-obs`.
