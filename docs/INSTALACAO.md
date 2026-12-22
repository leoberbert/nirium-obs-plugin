# Instalação

Baixe o arquivo da [página de releases](https://github.com/leoberbert/nirium-obs-plugin/releases/latest). Feche o OBS Studio antes de instalar.

| Sistema | Arquivo da release | Seção |
|---|---|---|
| Windows | `niriun-obs-<versão>-windows-x64-setup.exe` (instalador) ou `...-portable.zip` | [Windows](#windows) |
| Linux (OBS do sistema, AppImage, compilado) | `niriun-obs-<versão>-linux-x64.tar.gz` | [Linux](#linux) |
| Linux (OBS em Flatpak) | `niriun-obs-<versão>-obs-flatpak.flatpak` | [Flatpak](#flatpak-comobsprojectstudio) |

## Requisitos

- Windows 10 ou 11 (64 bits) ou Linux 64 bits.
- OBS Studio **32.x ou 33.x** (testado: 32.2.2 e 33.0.3). O plugin usa o FFmpeg do próprio OBS e se recusa a carregar se a versão maior da `libavcodec` for diferente (hoje `avcodec-62`). Em outra versão do OBS, [compile o plugin](COMPILAR.md) contra ela.
- Celular Android com o app [Niriun](https://play.google.com/store/apps/details?id=com.niriun.app), na versão atual da Google Play.
- *Opcional (USB):* `adb` no PATH ou o Android SDK instalado.

## Windows

### Opção 1: instalador (recomendado)

1. Baixe `niriun-obs-<versão>-windows-x64-setup.exe`.
2. Execute (pede permissão de administrador). Ele acha sozinho a pasta do OBS (`C:\Program Files\obs-studio`) e avisa se não encontrar. Escolhe sozinho o formato de pastas conforme a versão do OBS (32 ou 33).
3. Avance até o fim e abra o OBS.

Para remover: **Configurações → Aplicativos → Niriun - plugin para OBS Studio → Desinstalar**.

### Opção 2: pacote portátil

1. Baixe `niriun-obs-<versão>-windows-x64-portable.zip` e descompacte.
2. **OBS 32:** copie as pastas `obs-plugins` e `data` para dentro da pasta do OBS, aceitando mesclar:

   | Arquivo | Destino |
   |---|---|
   | `obs-plugins\64bit\niriun-obs.dll` | `C:\Program Files\obs-studio\obs-plugins\64bit\` |
   | `data\obs-plugins\niriun-obs\locale\*.ini` | `C:\Program Files\obs-studio\data\obs-plugins\niriun-obs\locale\` |

   Em um OBS **portátil**, use a pasta onde ele foi descompactado no lugar de `C:\Program Files\obs-studio`.

   **OBS 33 ou mais novo** (a pasta do OBS tem `core\` em vez de `obs-plugins\`): copie a pasta `plugins` do zip para a pasta do OBS:

   | Arquivo | Destino |
   |---|---|
   | `plugins\niriun-obs\niriun-obs.dll` | `<pasta do OBS>\plugins\niriun-obs\` |
   | `plugins\niriun-obs\data\locale\*.ini` | `<pasta do OBS>\plugins\niriun-obs\data\locale\` |

### Opção 3: só para o seu usuário (sem administrador)

Com o código-fonte baixado, no PowerShell:

```powershell
scripts\install-windows.ps1        # instala em %APPDATA%\obs-studio\plugins\niriun-obs
```

## Linux

> **Estado:** o pacote `.tar.gz` traz o `.so` compilado na CI (Ubuntu 24.04). O plugin foi executado dentro do OBS Flatpak 33.0.3 com o app Niriun real. A instalação nativa (OBS do sistema, AppImage) compila, linka sem avisos com OBS 33 e FFmpeg 8 e passa nos testes do protocolo, mas **ainda não foi executada dentro do OBS nativo**. Se tentar, relate o resultado nas [issues](https://github.com/leoberbert/nirium-obs-plugin/issues).

### Pelo pacote da release (sem compilar)

```bash
tar xzf niriun-obs-<versão>-linux-x64.tar.gz
cd niriun-obs-<versão>-linux-x64
scripts/install-linux.sh              # instala em ~/.config/obs-studio/plugins/niriun-obs
scripts/install-linux.sh --uninstall  # remove
```

O `.so` precisa do mesmo FFmpeg do seu OBS. Se o log do OBS reclamar de `libavcodec major version`, compile o plugin (próxima seção).

### Compilando

**1. Dependências** (cabeçalhos de desenvolvimento do OBS e do FFmpeg, versão compatível com o seu OBS 32.x ou 33.x):

```bash
# Debian/Ubuntu
sudo apt install build-essential cmake pkg-config git libobs-dev obs-studio libavcodec-dev libavutil-dev libsimde-dev
# Fedora
sudo dnf install gcc-c++ cmake pkgconf-pkg-config git obs-studio-devel ffmpeg-free-devel
# Arch
sudo pacman -S base-devel cmake git obs-studio ffmpeg
```

**2. Compilar**

```bash
git clone https://github.com/leoberbert/nirium-obs-plugin.git && cd nirium-obs-plugin
cmake -S . -B build -DCMAKE_BUILD_TYPE=RelWithDebInfo
cmake --build build
ctest --test-dir build                 # testes do protocolo (opcional)
```

**3. Instalar** (feche o OBS antes). Escolha uma das formas:

- **OBS do sistema (apt, dnf, pacman), todos os usuários:**

  ```bash
  sudo cmake --install build --prefix /usr
  ```

  Isso coloca `niriun-obs.so` em `/usr/lib/obs-plugins/` (em algumas distros a pasta é `/usr/lib64/obs-plugins/` ou `/usr/lib/x86_64-linux-gnu/obs-plugins/`; se for o seu caso, copie o `.so` para lá) e os idiomas em `/usr/share/obs/obs-plugins/niriun-obs/locale/`.

- **Só para o seu usuário (sem sudo)**, funciona com o OBS do sistema, AppImage ou OBS compilado:

  ```bash
  scripts/install-linux.sh
  ```

- **OBS portátil** (pasta descompactada, tarball ou AppImage extraído com `--appimage-extract`): copie para dentro da pasta do OBS, mantendo a mesma estrutura do plugin do usuário:

  ```bash
  P=/caminho/do/obs/plugins/niriun-obs      # ou o diretório de plugins do seu build do OBS
  mkdir -p "$P/bin/64bit" "$P/data/locale"
  cp build/niriun-obs.so "$P/bin/64bit/"
  cp data/locale/*.ini "$P/data/locale/"
  ```

  Se o seu OBS compilado usa `--prefix`, use `cmake --install build --prefix <esse prefixo>`.

**4. Rede:** o OBS precisa receber o beacon UDP **4698** (multicast) e abrir TCP **4699** até o celular (a descoberta por varredura usa a TCP **4697**). Com firewall ativo, libere a UDP 4698 de entrada. Com `ufw`: `sudo ufw allow in proto udp from 192.168.0.0/16 to any port 4698` (ajuste a faixa da sua rede). Digitar o IP à mão funciona sem isso.

No Linux o log do OBS fica em `~/.config/obs-studio/logs/`.

Para remover: `scripts/install-linux.sh --uninstall`, ou apague `niriun-obs.so` e a pasta de dados que você copiou.

### Flatpak (`com.obsproject.Studio`)

O `.so` do sistema não carrega no sandbox; o plugin vai como extensão do OBS Flatpak. Testado com OBS 33.0.3 (runtime 26.08), com o app Niriun real.

1. Instale o OBS Studio pelo Flatpak, se ainda não tiver: `flatpak install flathub com.obsproject.Studio`.
2. Baixe `niriun-obs-<versão>-obs-flatpak.flatpak` na [página de Releases](https://github.com/leoberbert/nirium-obs-plugin/releases).
3. Feche o OBS e instale a extensão:

   ```bash
   flatpak install --user niriun-obs-<versão>-obs-flatpak.flatpak
   ```

   Se o OBS estiver instalado para todo o sistema (e não só para o seu usuário), use `--system` no lugar de `--user`.
4. Confira: `flatpak list | grep -i niriun` deve mostrar `com.obsproject.Studio.Plugin.Niriun`.
5. Abra o OBS Flatpak, clique em **Fontes → +** e escolha **Niriun**. Se o celular não aparecer na lista de WiFi, libere a UDP 4698 no firewall.
6. Para atualizar, baixe o `.flatpak` da versão nova e rode o mesmo comando. Para remover: `flatpak uninstall com.obsproject.Studio.Plugin.Niriun`.

Dentro do sandbox o Wi-Fi funciona, mas o **`adb` (USB) não está disponível**; use Wi-Fi ou IP manual. O log fica em `~/.var/app/com.obsproject.Studio/config/obs-studio/logs/`.

Para compilar você mesmo (precisa de `flatpak-builder` e `org.freedesktop.Sdk//26.08`):

```bash
flatpak-builder --disable-rofiles-fuse --default-branch=stable --user --install --force-clean build-flatpak packaging/flatpak/com.obsproject.Studio.Plugin.Niriun.yml
```

## Conferir se instalou

Abra o OBS, clique em **Fontes → +** e procure **Niriun** na lista. Se não aparecer, veja **Ajuda → Arquivos de log → Ver log atual** e procure por `niriun-obs`: a linha `module loaded` indica que o plugin carregou.

Para conectar o celular, siga o [guia visual de primeiros passos](PRIMEIROS-PASSOS.md). Se algo der errado, veja [Problemas comuns](PROBLEMAS.md).
