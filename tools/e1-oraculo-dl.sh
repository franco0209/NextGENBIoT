#!/usr/bin/env bash
# Oráculo DL (docs/plan.md): ejecuta un eNB con la RADIO FALSA de captura y los ajustes exactos de campo
# (compose.fix21.yaml de Narrowcast-NB) y guarda la huella de cada subtrama transmitida.
# No emite: el contenedor no tiene red ni acceso a ningún USRP (liboai_device.so apunta a la radio falsa).
#   tools/e1-oraculo-dl.sh IMAGEN SALIDA [SEGUNDOS] [reposo|acceso]
# reposo: sin UE; cubre NPSS, NSSS, MIB-NB y SIB.
# acceso: además inyecta en el MAC real un Msg1 (subtrama 15000) y un Msg3 con los ganchos del fork
#         (OAI_NB_FAKE_MSG1, OAI_NB_FAKE_MSG3, que también dan por recibido el ACK del Msg4). Cubre el RAR,
#         la DCI del Msg3 y el Msg4, que es donde fix21 cambió el enlace descendente.
# Antes de comparar una versión nueva, graba la referencia DOS veces y exige que sean idénticas.
# Después: python3 tools/comparar_dl.py oraculo/dl/referencia oraculo/dl/<nueva> --desde <marca> --iq
# RADIO=x300: en vez de la radio falsa, el controlador REAL del USRP y la libuhd real contra un X300 simulado
#   (tools/radio-falsa/x300_simulado.cpp). Las huellas se comparan igual: si el controlador entrega las muestras, la
#   escala y las marcas de tiempo correctas, salen idénticas. X300_DESBORDES="12,20.5" provoca RX OVERFLOW. Añade radio.txt (frecuencias, ganancias, fallos).
# SIN_RITMO=1: la radio falsa no espera al reloj (SEG sigue siendo tiempo de reloj: salen más subtramas).
# HSFN=N, MSG1=SUBTRAMA: H-SFN inicial y subtrama absoluta del Msg1 falso (tools/vuelta-hipertrama.sh).
# AJUSTES="paging = 1; inactividad = 20;": más NB_IoT_ajustes, escritos como en el .conf.
# PERFIL=1: con radio falsa, funciones que consumen CPU (python3 tools/perfil.py <captura>).
# Con RADIO=x300 y SIN_RITMO=0, buscar [PERFIL] en enb.log para envíos tardíos o separados
# por más de 2 ms. Tiempos en µs salvo mono (segundos del reloj simulado). Retraso negativo = margen.
# También graba tiempos.txt (cuánto tarda el hilo de radio por subtrama): python3 tools/tiempos.py <captura>.
#
# La radio falsa se compila al momento desde tools/radio-falsa con las cabeceras de la propia imagen.
# Para probar la imagen liviana (solo el binario: sin gcc, sin python), dar en HERRAMIENTAS la imagen de
# compilación de donde salió: de ella se toman la radio falsa y el MME mínimo, que corre en otro contenedor con
# la misma red aislada.  HERRAMIENTAS=nextgenbiot/e3a:o8 tools/e1-oraculo-dl.sh nextgenbiot/enb:22.04 ...
set -euo pipefail
cd "$(dirname "$0")/.."
IMG=${1:?imagen}; SALIDA=${2:?directorio de salida}; SEG=${3:-30}; MODO=${4:-reposo}
case "$MODO" in
  reposo) ACCESO=() ;;
  acceso) ACCESO=(-e OAI_NB_FAKE_MSG1=15000 -e OAI_NB_FAKE_MSG3=1); (( SEG >= 25 || ${SIN_RITMO:-0} == 1 )) || { echo "acceso necesita >= 25 s" >&2; exit 64; } ;;
  *) echo "modo desconocido: $MODO" >&2; exit 64 ;;
esac
# PRB=6 prueba el ancla de 457,5 kHz manteniendo la portadora en 931,800 MHz.
case ${PRB:-25} in
  25) PRB=25; TASA=7680000; CENTRO=929992500 ;;
  6) TASA=1920000; CENTRO=931342500 ;;
  *) echo "PRB debe ser 6 o 25" >&2; exit 64 ;;
esac
DESDE=$((TASA * ${IQ_DESDE_S:-10}))  # un segundo de IQ, usar 15 para RAR y Msg4
MUESTRAS=$TASA
mkdir -p "$SALIDA"
SALIDA=$(cd "$SALIDA" && pwd)

# Configuración de campo (fix21): banda 8, 25 PRB, ganancia 0, PLMN 999/70. Sin red: el S1 Setup lo contesta
# tools/mme-minimo/mme_minimo.py dentro del mismo contenedor (sin él, el eNB no arranca la capa física).
sed -e 's/@BAND@/8/' -e 's/@UL_OFFSET@/-45000000/' -e 's/@TX_GAIN@/0/' -e 's/@MCC@/999/' -e 's/@MNC@/70/' \
    -e "s/@N_RB_DL@/$PRB/" -e "s/929992500L/${CENTRO}L/" -e 's/@MME_IP@/127.0.0.2/' -e 's#@ENB_IP@#127.0.0.1#g' \
    config/enb.fix21.conf.tmpl > "$SALIDA/enb.conf"
# Modo acceso: la referencia (8bb4c94) lee los ganchos de las variables OAI_NB_FAKE_*; desde E4b se leen de
# la sección NB_IoT_ajustes del .conf. Se pasan las dos cosas: cada versión ignora la que no conoce.
if [[ $MODO == acceso ]]; then
  AJUSTES+=" pruebas = { ${HSFN:+hsfn_inicial = $HSFN; }msg1_falso = ${MSG1:-15000}; msg3_falso = true; };"
fi
[[ -z ${AJUSTES:-} ]] || printf '\nNB_IoT_ajustes = { %s };\n' "$AJUSTES" >> "$SALIDA/enb.conf"

HERR=${HERRAMIENTAS:-$IMG}
RADIO_SO="$SALIDA/liboai_device.so"
docker run --rm --network none -v "$PWD/tools/radio-falsa:/radio:ro" --entrypoint bash "$HERR" -ec '
  if [[ $1 == x300 ]]; then
    python3 /radio/generar_usrp_base.py /usr/local/include/uhd/usrp/multi_usrp.hpp > /tmp/usrp_base.hpp
    g++ -std=c++17 -shared -fPIC -O2 -Wall -I/tmp /radio/x300_simulado.cpp -o /tmp/r.so -luhd
  else
    gcc -std=gnu99 -shared -fPIC -O2 -Wall -I/opt/oai/targets/ARCH/COMMON /radio/captura.c -o /tmp/r.so
  fi
  cat /tmp/r.so' - "${RADIO:-falsa}" > "$RADIO_SO"
test -s "$RADIO_SO"

if [[ -z ${HERRAMIENTAS:-} && ${RADIO:-falsa} != x300 ]]; then
  ARRANQUE=(--entrypoint bash "$IMG" -ec "
    cd /opt/oai/cmake_targets/lte_build_oai/build
    ln -sf /captura/liboai_device.so liboai_device.so
    python3 /mme/mme_minimo.py 127.0.0.2 /captura/mme.log &
    sleep 1
    timeout -s INT $SEG ./lte-softmodem -O /captura/enb.conf -S > /captura/enb.log 2>&1 || true")
  RED=none
else
  MME=$(docker run -d --rm --network none -v "$SALIDA:/captura" -v "$PWD/tools/mme-minimo:/mme:ro" \
        --entrypoint python3 "$HERR" /mme/mme_minimo.py 127.0.0.2 /captura/mme.log)
  trap 'docker stop -t 1 "$MME" >/dev/null 2>&1 || true' EXIT
  sleep 1
  if [[ ${RADIO:-falsa} == x300 ]]; then
    MONTAR=(-v "$RADIO_SO:/x300_simulado.so:ro"); PRE="LD_PRELOAD=/x300_simulado.so"
  else
    MONTAR=(-v "$RADIO_SO:/opt/nextgenbiot/liboai_device.so:ro"); PRE=""
  fi
  ARRANQUE=("${MONTAR[@]}" --entrypoint bash "$IMG" -ec "
    $PRE timeout -s INT $SEG /opt/nextgenbiot/lte-softmodem -O /captura/enb.conf -S > /captura/enb.log 2>&1 || true")
  RED=container:$MME
fi
docker run --rm --network "$RED" --cap-add SYS_NICE --cap-add IPC_LOCK --ulimit memlock=-1:-1 \
  -v "$SALIDA:/captura" -v "$PWD/tools/mme-minimo:/mme:ro" \
  -e NB_PERFIL_MEMORIA -e NB_CAPTURA_DIR=/captura -e NB_CAPTURA_DESDE="$DESDE" -e NB_CAPTURA_MUESTRAS="$MUESTRAS" \
  -e NB_CAPTURA_SIN_RITMO="${SIN_RITMO:-0}" -e NB_CAPTURA_PERFIL="${PERFIL:-0}" -e X300_DESBORDES="${X300_DESBORDES:-}" -e CAMPO_FIX21=1 -e OAI_NB_TX4=1 -e OAI_NB_REL135=1 -e OAI_NB_CRS=0 -e OAI_NB_OPMODE=standalone \
  -e OAI_NB_TX_SHIFT=2 -e OAI_NB_UL_1807=1 -e OAI_NB_FIX16=1 -e OAI_NB_UL_CFO=0 -e OAI_NB_USS_G8=1 \
  -e OAI_NB_CP_CIOT=1 -e OAI_NB_TURBO2=1 "${ACCESO[@]}" "${ARRANQUE[@]}"
if [[ ${PERFIL:-0} == 1 ]]; then
  docker run --rm --network none --entrypoint nm "$HERR" -nC /opt/oai/cmake_targets/lte_build_oai/build/lte-softmodem > "$SALIDA/simbolos.txt"
fi
wc -l "$SALIDA/huellas.txt"
grep -m3 -E 'CAPTURA|NB-IoT runtime options' "$SALIDA/enb.log" || true
if [[ $MODO == acceso ]] && ! grep -q 'FAKE_MSG1 injected' "$SALIDA/enb.log"; then
  echo "AVISO: el Msg1 falso no llegó a inyectarse; la captura no cubre el acceso" >&2; exit 1
fi
