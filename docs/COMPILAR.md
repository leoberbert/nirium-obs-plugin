# Compilar

## Windows

Visual Studio 2022, CMake 3.20+ e git:

```powershell
scripts\fetch-windows-deps.ps1                  # cabeçalhos e bibliotecas do OBS instalado (-ObsDir para outra pasta)
cmake -S . -B build -G "Visual Studio 17 2022" -A x64 -DNIRIUN_DEPS_DIR="$PWD\deps"
cmake --build build --config RelWithDebInfo
ctest --test-dir build -C RelWithDebInfo        # testes do protocolo
scripts\install-windows.ps1                     # instala para o seu usuário
```

`scripts\install-windows.ps1 -Scope Machine` instala na pasta do OBS (PowerShell como administrador, ou direto em um OBS portátil) e escolhe o formato de pastas do OBS 32 ou 33.

## Linux

Veja [Instalação → Linux](INSTALACAO.md#compilando) para as dependências, a compilação e as formas de instalar, inclusive a [extensão Flatpak](INSTALACAO.md#flatpak-comobsprojectstudio).

## macOS

`cmake -S . -B build` com `libobs`, `obs-frontend-api` e FFmpeg disponíveis. O macOS não foi compilado.

## Gerar o instalador (GitHub Actions)

O workflow [`release.yml`](../.github/workflows/release.yml) é **manual** e publica uma GitHub Release com o instalador (`.exe`, Inno Setup), o pacote portátil (`.zip`), o pacote Linux (`.tar.gz`), a extensão Flatpak (`.flatpak`) e o `SHA256SUMS.txt`:

1. Ajuste a versão em `CMakeLists.txt` (`project(niriun-obs VERSION x.y.z ...)`) e faça merge na `master`.
2. **Actions → Release → Run workflow**, informando a tag `vx.y.z` (e marcando *prerelease*, se for o caso).

O workflow confere a tag, roda o CI, compila e publica. Detalhes em [`ci-cd.md`](ci-cd.md). O [`ci.yml`](../.github/workflows/ci.yml) compila e testa a cada push na `master` e em pull requests.

Para gerar o instalador na sua máquina: instale o [Inno Setup 6](https://jrsoftware.org/isinfo.php), rode `cmake --install build --config RelWithDebInfo --prefix dist` e depois `iscc /DAppVersion=<versão> installer\niriun-obs.iss`. O resultado fica em `dist-installer\`.
