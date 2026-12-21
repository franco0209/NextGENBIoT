#!/usr/bin/env bash
# Decodifica con srsRAN 4G (receptor ajeno) lo que manda nb/phy/dl con R de 1 a 128: nb/pruebas/juez_srsran.cpp.
#   tools/juez-srsran.sh [CARPETA_NB]      CARPETA_NB: por defecto nb; otra, para probar una versión anterior
# Sin radio ni eNB. La primera vez descarga y compila la capa física de srsRAN (unos minutos) en
# SRSRAN_DIR (por defecto ~/.cache/nextgenbiot/srsran). Necesita g++ >= 10, cmake, git, libfftw3-dev, libmbedtls-dev,
# libboost-program-options-dev, libconfig++-dev y libsctp-dev. srsRAN es AGPL: no se copia ni se enlaza en el eNB.
set -euo pipefail
cd "$(dirname "$0")/.."
NB=$(realpath "${1:-nb}")
DIR=${SRSRAN_DIR:-$HOME/.cache/nextgenbiot/srsran}
COMMIT=9d2aac7dcbc65f3bce8b9f1dd77a6fe631fd477a
BIB=$DIR/build/lib/src/phy/libsrsran_phy.a
if [[ ! -s $BIB ]]; then
  mkdir -p "$DIR/src" "$DIR/build"
  git -C "$DIR/src" init -q
  git -C "$DIR/src" fetch -q --depth 1 https://github.com/srsran/srsRAN_4G "$COMMIT"
  git -C "$DIR/src" checkout -q FETCH_HEAD
  (cd "$DIR/build" && cmake -DCMAKE_BUILD_TYPE=Release -DENABLE_SRSUE=OFF -DENABLE_SRSENB=OFF -DENABLE_SRSEPC=OFF \
     -DENABLE_GUI=OFF -DENABLE_RF_PLUGINS=OFF -DENABLE_WERROR=OFF ../src && make -j"${JOBS:-$(nproc)}" srsran_phy) \
    > "$DIR/compilacion.log" 2>&1 || { tail -n 30 "$DIR/compilacion.log" >&2; exit 1; }
fi
tmp=$(mktemp -d); trap 'rm -rf "$tmp"' EXIT
g++ -std=c++20 -O3 -march=native -w -I"$DIR/src/lib/include" -I"$DIR/build/lib/include" -I"$NB/phy/dl" \
  nb/pruebas/juez_srsran.cpp "$NB/phy/dl/nb_dl.cpp" "$BIB" -lfftw3f -lpthread -lm -o "$tmp/juez"
"$tmp/juez"
