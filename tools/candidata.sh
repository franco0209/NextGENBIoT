#!/usr/bin/env bash
# Compila el árbol actual de enb/ encima de la referencia y lo compara con ella (oráculo DL, docs/plan.md).
# No emite: todo corre con la radio falsa y sin red.
#   tools/candidata.sh NOMBRE [SEGUNDOS]
# Resultado: imagen nextgenbiot/candidata:NOMBRE, capturas en oraculo/dl/NOMBRE-{reposo,acceso} y el veredicto
# de tools/comparar_dl.py contra oraculo/dl/referencia-{reposo,acceso}. La referencia se graba (dos veces por
# modo) la primera vez que hace falta.
set -euo pipefail
cd "$(dirname "$0")/.."
NOMBRE=${1:?nombre de la candidata}; SEG=${2:-40}
REF=nextgenbiot/referencia:8bb4c94
IMG=nextgenbiot/candidata:$NOMBRE
DESDE=$((7680000 * 5))   # ignora los primeros 5 s de arranque

docker image inspect "$REF" >/dev/null || { echo "Falta la referencia: tools/e1-referencia.sh" >&2; exit 1; }
# Desde E2 la candidata se compila desde cero con la construcción nueva (docker/e2), sobre la cadena de la
# referencia. docker/candidata (compilar encima de la referencia con el CMake de OAI) solo sirve hasta E1.
docker build -f "${DOCKERFILE:-docker/e2/Dockerfile}" --build-arg BASE="$REF" -t "$IMG" .
docker builder prune -f >/dev/null 2>&1 || true

estado=0
for modo in reposo acceso; do
  for n in 1 2; do
    d=oraculo/dl/referencia-$modo-$n
    [[ -s $d/huellas.txt ]] || tools/e1-oraculo-dl.sh "$REF" "$d" "$SEG" "$modo"
  done
  echo "== referencia $modo: ¿es determinista?"
  python3 tools/comparar_dl.py "oraculo/dl/referencia-$modo-1" "oraculo/dl/referencia-$modo-2" --desde "$DESDE" \
    || { echo "La referencia $modo no se repite: el oráculo no sirve en este modo" >&2; estado=1; continue; }
  tools/e1-oraculo-dl.sh "$IMG" "oraculo/dl/$NOMBRE-$modo" "$SEG" "$modo"
  echo "== $NOMBRE $modo frente a la referencia"
  python3 tools/comparar_dl.py "oraculo/dl/referencia-$modo-1" "oraculo/dl/$NOMBRE-$modo" --desde "$DESDE" --iq || estado=1
done
exit $estado
