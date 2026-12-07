#!/usr/bin/env bash
# Installs niriun-obs.so into OBS Studio on Linux (per user, no root needed).
#
#   scripts/install-linux.sh                 # native OBS: ~/.config/obs-studio/plugins/niriun-obs
#   scripts/install-linux.sh --flatpak       # Flatpak OBS: ~/.var/app/com.obsproject.Studio/config/obs-studio/plugins/niriun-obs
#   scripts/install-linux.sh --uninstall [--flatpak]
#   SO=/path/to/niriun-obs.so scripts/install-linux.sh
set -euo pipefail

root="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
# Source tree: build/niriun-obs.so + data/locale. Release tarball: lib/obs-plugins/niriun-obs.so + share/obs/.../locale.
if [ -f "$root/lib/obs-plugins/niriun-obs.so" ]; then
  default_so="$root/lib/obs-plugins/niriun-obs.so"
  locale="$root/share/obs/obs-plugins/niriun-obs/locale"
else
  default_so="$root/build/niriun-obs.so"
  locale="$root/data/locale"
fi
so="${SO:-$default_so}"
config="${XDG_CONFIG_HOME:-$HOME/.config}"
uninstall=0

for a in "$@"; do
  case "$a" in
    --flatpak) config="$HOME/.var/app/com.obsproject.Studio/config" ;;
    --uninstall) uninstall=1 ;;
    -h|--help) sed -n '2,7p' "$0"; exit 0 ;;
    *) echo "unknown option: $a" >&2; exit 2 ;;
  esac
done

dest="$config/obs-studio/plugins/niriun-obs"

if [ "$uninstall" = 1 ]; then
  rm -rf "$dest"
  echo "removed $dest"
  exit 0
fi

[ -f "$so" ] || { echo "plugin not found: $so (build it first: cmake -S . -B build && cmake --build build)" >&2; exit 1; }

mkdir -p "$dest/bin/64bit" "$dest/data"
install -m 755 "$so" "$dest/bin/64bit/niriun-obs.so"
rm -rf "$dest/data/locale"
cp -r "$locale" "$dest/data/locale"
echo "installed to $dest - restart OBS Studio"
