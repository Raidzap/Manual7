#!/bin/bash
# No PC: envia o codigo ao iPhone por SSH, compila la e instala em ~/.local.
# IPHONE=host escolhe o aparelho (padrao: "iphone"); TESTES=ON compila e roda os testes.
# Um compilador extraido em ~/.cache/m7-build/raiz (com env.sh) e usado se existir;
# sem ele, valem os pacotes instalados no aparelho.
set -euo pipefail
cd "$(dirname "$(realpath "$0")")/.."
H=${IPHONE:-iphone}
tar cz linux Core | ssh "$H" 'mkdir -p ~/.cache/m7-build && cd ~/.cache/m7-build && rm -rf fonte && mkdir fonte && tar xzm -C fonte'
ssh "$H" "TESTES=${TESTES:-OFF} bash -s" <<'R'
set -eo pipefail
T=~/.cache/m7-build; cd $T
[ ! -f env.sh ] || . ./env.sh
QSB=$T/raiz/usr/lib/qt6/bin/qsb; [ -x $QSB ] || QSB=/usr/lib/qt6/bin/qsb
cmake -S fonte/linux -B build-linux -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH=/usr \
  -DCMAKE_INSTALL_PREFIX=$HOME/.local -DQSB_EXECUTABLE=$QSB -DOMACAM_BUILD_TESTS=$TESTES > cmake.log 2>&1 || { tail -30 cmake.log; exit 1; }
nice -n 10 ninja -C build-linux 2>&1 | tail -40
[ $TESTES != ON ] || ctest --test-dir build-linux --output-on-failure
if env -u LD_LIBRARY_PATH ldd build-linux/m7camera | grep "not found"; then exit 1; fi
ninja -C build-linux install | tail -2
sed -i "s#^Exec=.*#Exec=$HOME/.local/bin/m7camera#" ~/.local/share/applications/dev.manual7.camera.desktop
R
