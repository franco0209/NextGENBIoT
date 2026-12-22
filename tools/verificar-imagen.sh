#!/usr/bin/env bash
# Verifica la pareja de imágenes con radio simulada y sin red exterior.
# tools/verificar-imagen.sh NOMBRE IMAGEN_EJECUCION IMAGEN_COMPILACION [SEGUNDOS]
set -euo pipefail
cd "$(dirname "$0")/.."
nombre=${1:?nombre}
img=${2:?imagen de ejecución}
export HERRAMIENTAS=${3:?imagen de compilación}
seg=${4:-14}
ref=${REF:-oraculo/dl/o8-22}
ref_acceso=${REF_ACCESO:-oraculo/dl/o24}   # desde O24 las concesiones de subida van con otro MCS (ver candidata.sh)
[[ $nombre =~ ^[a-zA-Z0-9_-]+$ ]] || exit 64
for r in "$ref-reposo" "$ref_acceso-acceso"; do
  test -s "$r/huellas.txt" || { echo "Falta $r" >&2; exit 1; }
done
mkdir -p oraculo
dir=$(mktemp -d "oraculo/$nombre.XXXXXXXX")
echo "Resultados en $dir"
for caso in reposo acceso x300 desborde; do
  modo=$caso radio=falsa ritmo=1 cortes='' tiempo=$seg
  case $caso in
    x300) modo=acceso radio=x300 ;;
    desborde) modo=reposo radio=x300 ritmo=0 cortes=6.5,9 tiempo=22 ;;
  esac
  out="$dir/$caso"
  echo "== $caso"
  RADIO=$radio SIN_RITMO=$ritmo X300_DESBORDES=$cortes \
    tools/e1-oraculo-dl.sh "$img" "$out" "$tiempo" "$modo"
  grep -q 'S1 Setup Response enviado' "$out/mme.log"
  if [[ $modo == acceso ]]; then
    grep -aq 'FAKE_MSG3 injected' "$out/enb.log"
    grep -aq 'MSG4 ACK:' "$out/enb.log"
  fi
  awk 'NR > 1 && $1 != anterior + 7680 {print "Discontinuidad en", NR; exit 1} {anterior=$1}' "$out/huellas.txt"
  r=$ref; [[ $modo == acceso ]] && r=$ref_acceso
  python3 tools/comparar_dl.py "$r-$modo" "$out" --desde 38400000 --iq
  if [[ $radio == x300 ]]; then
    grep -x 'fallos = 0' "$out/radio.txt"
    grep -x 'sin_escalar = 0' "$out/radio.txt"
  else
    python3 tools/tiempos.py "$out"
  fi
  if [[ $caso == desborde ]]; then
    grep -ao 'recepcion recuperada: .*' "$out/enb.log"
    test "$(grep -ac 'recepcion recuperada' "$out/enb.log")" = 2
  fi
done
PROCESOS=1 tools/banco-subida.sh tests/subida-limpia.txt "$dir/ul" "$HERRAMIENTAS"
python3 tools/verificar_subida.py tests/subida-limpia.txt "$dir/ul/banco.csv"
