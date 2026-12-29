#!/bin/bash
# No iPhone, na pasta extraida da release: instala o Manual7 em ~/.local, sem sudo.
set -euo pipefail
cd "$(dirname "$(realpath "$0")")"
P=$HOME/.local
if env -u LD_LIBRARY_PATH ldd m7camera | grep "not found"; then
  echo "Faltam bibliotecas ou a versao do Qt e outra: compile pelo codigo-fonte." >&2; exit 1
fi
install -Dm755 m7camera "$P/bin/m7camera"
install -Dm644 dev.manual7.camera.svg "$P/share/icons/hicolor/scalable/apps/dev.manual7.camera.svg"
install -Dm644 dev.manual7.camera.desktop "$P/share/applications/dev.manual7.camera.desktop"
sed -i "s#^Exec=.*#Exec=$P/bin/m7camera#" "$P/share/applications/dev.manual7.camera.desktop"
echo "Instalado. Abra Manual7 pelo menu."
