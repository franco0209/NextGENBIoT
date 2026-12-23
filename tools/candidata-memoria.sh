#!/usr/bin/env bash
# Candidata sin escribir en disco: compila el árbol actual sobre una imagen de compilación (BASE) con /opt/oai en memoria
# (tmpfs), ejecuta las pruebas del eNB y deja el binario. Para cuando no hay sitio para tools/candidata.sh: gasta unos
# 0,5 GB de RAM más lo que se recompile, y el disco solo para la imagen de ejecución (unos 10 MB).
#   tools/candidata-memoria.sh BASE SALIDA [NOMBRE]
# BASE: imagen de compilación configurada con el CMakeLists.txt actual (p. ej. nextgenbiot/candidata:dl2).
# SALIDA: carpeta donde quedan lte-softmodem, liboai_device.so (sin símbolos) y make.log; mejor en /tmp.
# NOMBRE: construye además nextgenbiot/ejecucion:NOMBRE (la imagen liviana con este binario) para
#   tools/verificar-imagen.sh NOMBRE nextgenbiot/ejecucion:NOMBRE BASE
# No sustituye a la construcción desde cero (DESDE_CERO=1 tools/candidata.sh).
set -euo pipefail
cd "$(dirname "$0")/.."
BASE=${1:?imagen de compilación}; SALIDA=${2:?carpeta de salida}; NOMBRE=${3:-}
[[ -z $NOMBRE || $NOMBRE =~ ^[a-zA-Z0-9_.-]+$ ]] || exit 64
mkdir -p "$SALIDA"
SALIDA=$(realpath "$SALIDA")
docker run --rm "$BASE" tar -C /opt -cf - oai | \
docker run -i --rm --network none --tmpfs /opt/oai:exec,size=4g --tmpfs /tmp:exec,size=2g \
  -v "$PWD/enb:/n/enb:ro" -v "$PWD/nb:/n/nb:ro" -v "$PWD/config:/n/config:ro" -v "$SALIDA:/salida" --entrypoint bash "$BASE" -ec '
  tar -C /opt -xf -
  cp -a /n/nb/. /opt/nb/
  cd /n/enb
  find . -type f | while read -r f; do
    cmp -s "$f" "/opt/oai/$f" || { mkdir -p "$(dirname "/opt/oai/$f")"; cp "$f" "/opt/oai/$f"; echo "cambia: $f"; }
  done
  cd /opt/oai && find . -type f ! -path "./cmake_targets/lte_build_oai/*" | while read -r f; do
    [ -e "/n/enb/$f" ] || { rm -f "$f"; echo "se quita: $f"; }
  done
  cd cmake_targets/lte_build_oai/build
  make -j4 lte-softmodem oai_usrpdevif narrowcast_sib1 > /salida/make.log 2>&1 || {
    grep -m30 -B2 -A6 "error" /salida/make.log; tail -n 30 /salida/make.log; exit 1; }
  grep -cE "Building C(XX)? object" /salida/make.log | sed "s/^/objetos recompilados: /"
  ./narrowcast_sib1
  gcc -c /opt/oai/common/utils/nb_ajustes.c -o /tmp/ajustes.o
  g++ -std=c++20 -O1 -I/opt/oai/common/utils /opt/nb/pruebas/config.cpp /opt/nb/config/nb_config.cpp /tmp/ajustes.o -lconfig -o /tmp/config
  /tmp/config /n/config/enb.fix21.conf.tmpl
  fallo=0
  for p in run exactitud memoria bajada planificador; do
    [ -f /opt/oai/tests/narrowcast/$p.py ] || continue
    python3 /opt/oai/tests/narrowcast/$p.py > /salida/$p.txt 2>&1 || fallo=1
    grep -v "note:\|^ *[0-9]* |\|^ *|\|In file included\|from /" /salida/$p.txt | tail -n 2
  done
  strip --strip-debug -o /salida/lte-softmodem lte-softmodem
  strip --strip-unneeded -o /salida/liboai_device.so liboai_usrpdevif.so
  exit $fallo'
if [[ -n $NOMBRE ]]; then
  printf 'FROM nextgenbiot/enb:22.04\nCOPY lte-softmodem liboai_device.so /opt/nextgenbiot/\nRUN ! ldd /opt/nextgenbiot/lte-softmodem | grep "not found"\n' > "$SALIDA/Dockerfile"
  docker build -q -t "nextgenbiot/ejecucion:$NOMBRE" "$SALIDA"
fi
