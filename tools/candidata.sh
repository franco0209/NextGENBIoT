#!/usr/bin/env bash
# Ciclo de trabajo: compila el árbol actual de enb/ en Ubuntu 22.04 y lo compara con la última versión aceptada
# (oráculo DL en reposo y en acceso, docs/plan.md). No emite: radio falsa y sin red. Tarda 1-2 minutos.
#   tools/candidata.sh NOMBRE [SEGUNDOS]
#     rápido: recompila solo lo que cambia respecto a BASE (docker/candidata). Si cambia un CMakeLists.txt, make vuelve
#     a configurar y lo recompila todo (unos 2 GB más de disco).
#   DESDE_CERO=1 tools/candidata.sh NOMBRE
#     definitivo: construye docker/e3a entero y prueba la imagen liviana (nextgenbiot/enb:22.04) tal cual.
# Variables: BASE=imagen de compilación de partida · REF=prefijo de la captura aceptada en reposo (oraculo/dl/o8-22:
# 22.04 con O8, idéntica a 16.04 con O8) · REF_ACCESO=la de acceso (oraculo/dl/m1; antes o24: desde O24 las concesiones de subida
# de más de 1000 bits van con otro MCS. m1: el MAC propio deja de preguntar a un módem que no contesta, y hasta ahí es igual que o24). Las capturas no se versionan: si
# faltan, se graban con una imagen de confianza:
#   SIN_RITMO=1 tools/e1-oraculo-dl.sh IMAGEN oraculo/dl/o8-22-reposo 14 reposo   (y o24-acceso ... acceso)
set -euo pipefail
cd "$(dirname "$0")/.."
NOMBRE=${1:?nombre de la candidata}; SEG=${2:-14}
BASE=${BASE:-nextgenbiot/compilacion:22.04}; REF=${REF:-oraculo/dl/o8-22}; REF_ACCESO=${REF_ACCESO:-oraculo/dl/m1}
DESDE=$((7680000 * 5))   # ignora los primeros 5 s de señal (arranque)
for r in "$REF-reposo" "$REF_ACCESO-acceso"; do
  [[ -s $r/huellas.txt ]] || { echo "Falta la captura de referencia $r (ver la cabecera)" >&2; exit 1; }
done

libre_mb=$(( $(df --output=avail -k / | tail -1) / 1024 ))
(( libre_mb >= 2500 )) || { echo "Hacen falta 2,5 GB libres en / y hay $libre_mb MB: borrar candidatas viejas" >&2; exit 1; }
# Docker copia las fuentes cuando le hacen falta, no al empezar: se construye desde una copia, para que editar mientras
# tanto no mezcle versiones.
ctx=$(mktemp -d); trap 'rm -rf "$ctx"' EXIT
cp -a enb nb docker .dockerignore "$ctx"/
mkdir "$ctx/config" && cp config/enb.fix21.conf.tmpl "$ctx/config/"

if [[ ${DESDE_CERO:-0} == 1 ]]; then
  export HERRAMIENTAS=nextgenbiot/compilacion:22.04
  docker image inspect nextgenbiot/uhd:4.10 >/dev/null 2>&1 || docker build -t nextgenbiot/uhd:4.10 docker/uhd
  IMG=nextgenbiot/enb:22.04
  docker build -f "$ctx/docker/e3a/Dockerfile" --target compilacion -t "$HERRAMIENTAS" "$ctx"
  docker build -f "$ctx/docker/e3a/Dockerfile" --target ejecucion -t "$IMG" "$ctx"
else
  IMG=nextgenbiot/candidata:$NOMBRE
  docker build -f "$ctx/docker/candidata/Dockerfile" --build-arg BASE="$BASE" -t "$IMG" "$ctx"
fi

docker builder prune -f --filter type=regular >/dev/null 2>&1 || true   # la caché de ccache se conserva

# Los dos modos a la vez: la carga no cambia lo que se emite. Para comparar tiempos, grabar de uno en uno.
pids=()
for m in reposo acceso; do
  SIN_RITMO=1 tools/e1-oraculo-dl.sh "$IMG" "oraculo/dl/$NOMBRE-$m" "$SEG" "$m" > "oraculo/dl/$NOMBRE-$m.txt" 2>&1 &
  pids+=($!)
done
estado=0
for p in "${pids[@]}"; do wait "$p" || estado=1; done
(( estado == 0 )) || { tail -n 20 oraculo/dl/"$NOMBRE"-{reposo,acceso}.txt >&2; exit 1; }
for r in "$REF-reposo" "$REF_ACCESO-acceso"; do
  m=${r##*-}
  echo "== $NOMBRE $m frente a $r"
  python3 tools/comparar_dl.py "$r" "oraculo/dl/$NOMBRE-$m" --desde "$DESDE" --iq || estado=1
done
python3 tools/tiempos.py "oraculo/dl/$NOMBRE-reposo" "oraculo/dl/$NOMBRE-acceso"
if [[ ${DESDE_CERO:-0} == 1 ]]; then
  # Qué emite la bajada según las órdenes del MAC, contra las huellas de OAI, y O20 (hace falta la imagen de compilación)
  docker run --rm --network none --cap-add SYS_NICE --cap-add IPC_LOCK --ulimit memlock=-1:-1 --entrypoint bash \
    "$HERRAMIENTAS" -c 'cd /opt/oai/cmake_targets/lte_build_oai/build && python3 /opt/oai/tests/narrowcast/planificador.py' || estado=1
  # La vuelta de la hipertrama (2 h 55 min), arrancando cerca de ella
  tools/vuelta-hipertrama.sh "$IMG" || estado=1
  # El controlador real del USRP y la libuhd real contra un X300 simulado: tiene que salir lo mismo que con la radio falsa
  RADIO=x300 SIN_RITMO=1 tools/e1-oraculo-dl.sh "$IMG" "oraculo/dl/$NOMBRE-x300" "$SEG" acceso > "oraculo/dl/$NOMBRE-x300.txt" 2>&1 || estado=1
  echo "== $NOMBRE con el controlador del USRP (X300 simulado) frente a $REF_ACCESO-acceso"
  python3 tools/comparar_dl.py "$REF_ACCESO-acceso" "oraculo/dl/$NOMBRE-x300" --desde "$DESDE" || estado=1
  grep -E "^(fallos|sin_escalar)" "oraculo/dl/$NOMBRE-x300/radio.txt"
  grep -qx "fallos = 0" "oraculo/dl/$NOMBRE-x300/radio.txt" || { echo "El X300 simulado detectó fallos de uso" >&2; estado=1; }
  # Al ritmo real y con dos RX OVERFLOW: el eNB tiene que seguir, y la bajada no puede notarlo
  RADIO=x300 X300_DESBORDES=6.5,9 tools/e1-oraculo-dl.sh "$IMG" "oraculo/dl/$NOMBRE-desborde" 22 reposo > "oraculo/dl/$NOMBRE-desborde.txt" 2>&1 || estado=1
  echo "== $NOMBRE con dos RX OVERFLOW (X300 simulado, ritmo real) frente a $REF-reposo"
  python3 tools/comparar_dl.py "$REF-reposo" "oraculo/dl/$NOMBRE-desborde" --desde "$DESDE" || estado=1
  grep -E "^fallos" "oraculo/dl/$NOMBRE-desborde/radio.txt"
  grep -aoE "recepcion recuperada: .*" "oraculo/dl/$NOMBRE-desborde/enb.log" || true
  (( $(grep -ac "recepcion recuperada" "oraculo/dl/$NOMBRE-desborde/enb.log") == 2 )) || { echo "No se recuperó de los dos RX OVERFLOW" >&2; estado=1; }
  grep -qx "fallos = 0" "oraculo/dl/$NOMBRE-desborde/radio.txt" || estado=1
fi
exit $estado
