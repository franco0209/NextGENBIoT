#!/usr/bin/env bash
# Exporta de una imagen compilada lo necesario para E2: la lista de compilación, los link.txt/flags.make/depend.make
# (si los hay), la lista de archivos usados y la huella de cada objeto sin depuración. No usa red ni radio.
#   tools/exportar_compilacion.sh IMAGEN SALIDA
set -euo pipefail
cd "$(dirname "$0")/.."
IMG=${1:?imagen}; OUT=${2:?directorio de salida}
BUILD=/opt/oai/cmake_targets/lte_build_oai/build
rm -rf "$OUT/build"; mkdir -p "$OUT/build"
docker run --rm --network none -v "$PWD/tools:/herramientas:ro" --entrypoint bash "$IMG" -ec "
  cd $BUILD
  python3 /herramientas/hashes_objetos.py $BUILD > /tmp/hashes.tsv
  tar c compile_commands.json \$(find CMakeFiles -name depend.make -o -name link.txt -o -name flags.make) -C /tmp hashes.tsv" \
  | tar x -C "$OUT/build"
mv "$OUT/build/hashes.tsv" "$OUT/hashes.tsv"
if find "$OUT/build/CMakeFiles" -name depend.make | grep -q .; then
  python3 tools/lista_compilada.py "$OUT/build" enb "$OUT" || true
fi
wc -l "$OUT/hashes.tsv"
