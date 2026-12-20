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
set -euo pipefail
cd "$(dirname "$0")/.."
IMG=${1:?imagen}; SALIDA=${2:?directorio de salida}; SEG=${3:-30}; MODO=${4:-reposo}
case "$MODO" in
  reposo) ACCESO=() ;;
  acceso) ACCESO=(-e OAI_NB_FAKE_MSG1=15000 -e OAI_NB_FAKE_MSG3=1); (( SEG >= 25 )) || { echo "acceso necesita >= 25 s" >&2; exit 64; } ;;
  *) echo "modo desconocido: $MODO" >&2; exit 64 ;;
esac
TASA=7680000                      # 25 PRB: OAI muestrea a 7,68 MS/s
DESDE=$((TASA * 10))              # ventana de IQ crudas: del segundo 10 al 11
MUESTRAS=$TASA
mkdir -p "$SALIDA"
SALIDA=$(cd "$SALIDA" && pwd)

# Configuración de campo (fix21): banda 8, 25 PRB, ganancia 0, PLMN 999/70. Sin red: el S1 Setup lo contesta
# tools/mme-minimo/mme_minimo.py dentro del mismo contenedor (sin él, el eNB no arranca la capa física).
sed -e 's/@BAND@/8/' -e 's/@UL_OFFSET@/-45000000/' -e 's/@TX_GAIN@/0/' -e 's/@MCC@/999/' -e 's/@MNC@/70/' \
    -e 's/@N_RB_DL@/25/' -e 's/@MME_IP@/127.0.0.2/' -e 's#@ENB_IP@#127.0.0.1#g' \
    config/enb.fix21.conf.tmpl > "$SALIDA/enb.conf"
# Modo acceso: la referencia (8bb4c94) lee los ganchos de las variables OAI_NB_FAKE_*; desde E4b se leen de
# la sección NB_IoT_ajustes del .conf. Se pasan las dos cosas: cada versión ignora la que no conoce.
if [[ $MODO == acceso ]]; then
  printf '\nNB_IoT_ajustes = { pruebas = { msg1_falso = 15000; msg3_falso = true; }; };\n' >> "$SALIDA/enb.conf"
fi

docker run --rm --network none --cap-add SYS_NICE --cap-add IPC_LOCK --ulimit memlock=-1:-1 \
  -v "$SALIDA:/captura" -v "$PWD/tools/mme-minimo:/mme:ro" \
  -e NB_CAPTURA_DIR=/captura -e NB_CAPTURA_DESDE="$DESDE" -e NB_CAPTURA_MUESTRAS="$MUESTRAS" \
  -e CAMPO_FIX21=1 -e OAI_NB_TX4=1 -e OAI_NB_REL135=1 -e OAI_NB_CRS=0 -e OAI_NB_OPMODE=standalone \
  -e OAI_NB_TX_SHIFT=2 -e OAI_NB_UL_1807=1 -e OAI_NB_FIX16=1 -e OAI_NB_UL_CFO=0 -e OAI_NB_USS_G8=1 \
  -e OAI_NB_CP_CIOT=1 -e OAI_NB_TURBO2=1 "${ACCESO[@]}" \
  --entrypoint bash "$IMG" -ec "
    cd /opt/oai/cmake_targets/lte_build_oai/build
    ln -sf /opt/radio-falsa/liboai_captura.so liboai_device.so
    python3 /mme/mme_minimo.py 127.0.0.2 /captura/mme.log &
    sleep 1
    timeout -s INT $SEG ./lte-softmodem -O /captura/enb.conf -S > /captura/enb.log 2>&1 || true
    ln -sf liboai_usrpdevif.so liboai_device.so"
wc -l "$SALIDA/huellas.txt"
grep -m3 -E 'CAPTURA|NB-IoT runtime options' "$SALIDA/enb.log" || true
if [[ $MODO == acceso ]] && ! grep -q 'FAKE_MSG1 injected' "$SALIDA/enb.log"; then
  echo "AVISO: el Msg1 falso no llegó a inyectarse; la captura no cubre el acceso" >&2; exit 1
fi
