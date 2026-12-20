#!/usr/bin/env bash
# E1 (docs/plan.md): construye la referencia de enb/ (OAI 8bb4c94 sin cambios) y exporta qué se compila.
# No usa radio. Necesita red para las dependencias de OAI y ~8 GB libres para Docker.
#   tools/e1-referencia.sh            construye la imagen y escribe oraculo/referencia/{usados,generados,definiciones}.txt
#   tools/e1-referencia.sh --solo-lista   no construye; solo vuelve a exportar desde la imagen existente
set -euo pipefail
cd "$(dirname "$0")/.."
IMG=nextgenbiot/referencia:8bb4c94
OUT=oraculo/referencia

if [[ ${1:-} != --solo-lista ]]; then
  libre_kb=$(df --output=avail -k / | tail -1)
  if (( libre_kb < 8 * 1024 * 1024 )); then
    echo "Hacen falta ~8 GB libres en / para construir la referencia; hay $((libre_kb / 1024 / 1024)) GB." >&2
    exit 1
  fi
  docker build -f docker/referencia/Dockerfile -t "$IMG" .
fi

rm -rf "$OUT/build"
mkdir -p "$OUT/build"
docker run --rm --network none --entrypoint bash "$IMG" -ec '
  cd /opt/oai/cmake_targets/lte_build_oai/build
  tar c compile_commands.json $(find CMakeFiles -name depend.make -o -name link.txt -o -name flags.make)' \
  | tar x -C "$OUT/build"
python3 tools/lista_compilada.py "$OUT/build" enb "$OUT"
echo "Listo: $OUT/resumen.md"
