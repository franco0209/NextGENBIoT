#!/usr/bin/env bash
# Banco de subida (docs/subida.md): pasa la señal del UE simulado (nb/sim) por los receptores NPUSCH y cuenta bloques perdidos.
#   tools/banco-subida.sh ESCENARIOS SALIDA [IMAGEN]
# ESCENARIOS: archivo con una línea por escenario (formato en nb/sim/banco_subida.cpp). Se reparten entre las CPU.
# No usa red ni radio. Resultado: SALIDA/banco.csv; se resume con tools/banco_subida.py.
set -euo pipefail
cd "$(dirname "$0")/.."
ESC=$(realpath "${1:?archivo de escenarios}"); SALIDA=${2:?directorio de salida}; IMG=${3:-nextgenbiot/compilacion:22.04}
mkdir -p "$SALIDA"; SALIDA=$(realpath "$SALIDA")
N=${PROCESOS:-$(nproc)}
# Configuración de campo con el contenedor sin red; el MME mínimo hace que el eNB llegue a abrir la radio
sed -e 's/@BAND@/8/' -e 's/@UL_OFFSET@/-45000000/' -e 's/@TX_GAIN@/0/' -e 's/@MCC@/999/' -e 's/@MNC@/70/' -e 's/@N_RB_DL@/25/' \
    -e 's/@MME_IP@/127.0.0.2/' -e 's#@ENB_IP@#127.0.0.1#g' config/enb.fix21.conf.tmpl > "$SALIDA/enb.conf"
docker run --rm --network none -v "$PWD/nb:/nb:ro" --entrypoint bash "$IMG" -ec '
  cd /opt/oai/cmake_targets/lte_build_oai/build
  # las mismas opciones con las que se compiló el receptor heredado
  OPC=$(python3 -c "
import json, shlex
for e in json.load(open(\"compile_commands.json\")):
    if e[\"file\"].endswith(\"ulsch_demodulation_NB_IoT.c\"):
        a = shlex.split(e[\"command\"]); print(\" \".join(shlex.quote(x) for x in a if x.startswith((\"-D\", \"-I\", \"-m\", \"-f\", \"-std\")))); break")
  eval "gcc $OPC -O2 -w -c /nb/sim/heredado.c -o /tmp/heredado.o"
  NUEVO=""; [ -f /nb/phy/ul/npusch.hpp ] && NUEVO=-DNB_RECEPTOR_NUEVO
  g++ -std=c++20 -O3 -march=haswell -ffast-math -Wall -Wextra -fPIC -shared -Wl,-Bsymbolic $NUEVO -I/opt/oai/targets/ARCH/COMMON /nb/sim/banco_subida.cpp /tmp/heredado.o -o /tmp/banco.so
  cat /tmp/banco.so' > "$SALIDA/liboai_device.so"
grep -vE '^\s*(#|$)' "$ESC" > "$SALIDA/todos.txt"
pids=()
for ((i = 0; i < N; i++)); do
  d="$SALIDA/p$i"; mkdir -p "$d"; rm -f "$d/banco.csv"
  awk -v n="$N" -v i="$i" 'NR % n == i' "$SALIDA/todos.txt" > "$d/banco.txt"
  [[ -s $d/banco.txt ]] || continue
  docker run --rm --network none --cap-add SYS_NICE --cap-add IPC_LOCK --ulimit memlock=-1:-1 -e NB_CAPTURA_DIR="/salida/p$i" \
    -v "$SALIDA:/salida" -v "$PWD/tools/mme-minimo:/mme:ro" --entrypoint bash "$IMG" -c "
    cd /opt/oai/cmake_targets/lte_build_oai/build; ln -sf /salida/liboai_device.so liboai_device.so
    python3 /mme/mme_minimo.py 127.0.0.2 /tmp/mme.log & sleep 1
    ./lte-softmodem -O /salida/enb.conf -S > /salida/p$i/enb.log 2>&1" &
  pids+=($!)
done
estado=0; for p in "${pids[@]}"; do wait "$p" || estado=1; done
{ echo "escenario,receptor,snr_db,bloques,fallos,falsos,tx_medias,us_por_subtrama,us_peor"; cat "$SALIDA"/p*/banco.csv; } > "$SALIDA/banco.csv"
(( estado == 0 )) || { tail -n 5 "$SALIDA"/p*/enb.log >&2; exit 1; }
wc -l "$SALIDA/banco.csv"
