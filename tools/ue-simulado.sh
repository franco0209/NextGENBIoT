#!/usr/bin/env bash
# UE simulado (docs/ue-simulado.md): el eNB completo contra un UE de prueba, sin radio ni red. Recorre NPRACH, RAR,
# Msg3, Msg4, ACK, Msg5 con NAS, estado RLC, NAS de bajada y su respuesta. No emite nada.
#   tools/ue-simulado.sh IMAGEN SALIDA [normal|nack|nackdl|sordodl|sinack|rlcmalo|rrcmalo|rrcantes|mudo|desfase]
# nack: el UE rechaza el primer Msg4 (debe repetirse); nackdl, los primeros datos de bajada; sordodl: no oye el segundo
# bloque de datos (ni ACK ni NACK). En los dos últimos el reenvío tiene que ser el mismo bloque con el mismo NDI.
# sinack: el ACK del Msg4 no sale al aire (con TURNO_SIN_ACK=1): el eNB tiene que darse cuenta de que el módem está conectado y
# el recorrido se completa sin otro preámbulo.
# rlcmalo: antes de su primer estado RLC envía PDU de RLC mal formadas (RLC_MALO=1..6: solo esa); el eNB las
# descarta y el intercambio termina en la misma conexión.
# rrcmalo: tras el Msg5 envía mensajes RRC bien codificados que no tocan (y uno cortado); rrcantes, antes del Msg5. El
# eNB los descarta: al MME solo llega lo que toca y el intercambio termina en la misma conexión.
# mudo (no envía el Msg3) y desfase (Msg3 una subtrama tarde) son controles negativos: deben quedarse sin Msg4.
# PRB=6: a 1,92 MS/s. UL_RECEPTOR=ambos|nuevo|heredado (ambos; a 1,92, solo nuevo, que es el valor por defecto). RETARDO (muestras a 7,68 MS/s), SEMILLA, PLAZO
# (subtramas), RITMO_US (1000 = tiempo real). NAS_SUBIDA y NAS_BAJADA: bytes de cada NAS (largos, obligan a partirlo
# en varios bloques). VECES: accesos completos seguidos (el segundo, como un módem reiniciado).
# LIBERAR=0: el MME no libera el contexto al final; 2: lo libera detrás del NAS de bajada, sin esperar la respuesta.
# REPOSO=1: tras el primer intercambio el UE calla; cuando el eNB deja de dar turnos tiene más datos y los pide con un
# NPRACH estando conectado. REPOSO=2: lo pide tras el primer bloque del NAS de bajada, con la bajada a medias (usar un
# NAS_BAJADA largo). Con REPOSO no se libera el contexto. NDI_RAR=1 (con REPOSO=1): el UE cuenta el Msg3 del RAR como NDI 0
# (otra lectura de la norma) y el primer acceso tiene que fallar y el segundo completarse.
# ICS=1: el NAS de bajada llega en un Initial Context Setup Request y se exige la respuesta del eNB.
# CAUSA=0..7: establishmentCause-NB del Msg3 (1, mo-Signalling). STMSI=1: los accesos pares se identifican con un S-TMSI;
# 2: los impares (usar con VECES). GUMMEI=1: el Msg5 lleva el MME en que se registró, con PLMN; 2: sin PLMN. En todos
# los accesos se comprueba que al MME lleguen la identidad y la causa de esa conexión.
# ESM=1: el Attach Request pide el procedimiento de información ESM; al MME tiene que llegar sin esa petición.
# UL_EN_NPRACH=1: el eNB concede los datos de subida por un tono fuera del NPRACH (ul_en_nprach en docs/configuracion.md).
# UL_ADAPTATIVA=1: concesiones de subida según la SNR medida (ul_adaptativa).
# TURNO_SIN_ACK=1: si no se oye el ACK del Msg4, turno de subida por si el módem ya está conectado (turno_sin_ack).
# MSG3_MCS=0..2: MCS del Msg3 (msg3_mcs): 2, 8 ms en QPSK, el de campo; 0, 32 ms en BPSK, que aguanta mucha menos señal.
# AJUSTES: más NB_IoT_ajustes, escritos como en el .conf (AJUSTES="paging = 1; inactividad = 20;").
# PIERDE=n: una de cada n subidas de datos no sale al aire; el eNB la pide otra vez y todo tiene que llegar igual.
# G_CSS=4: espacio de búsqueda común cada 64 subtramas en vez de 256, con los temporizadores del módem iguales en ms.
# MODEMS=n (caso normal): n módems en la misma celda, que entran con SEPARA subtramas entre uno y otro (320); a cada uno se le
# exige el recorrido entero. Registros en ue.log, ue2.log...
# DESAPARECEN=n (con MODEMS): los n primeros se apagan al recibir el NAS de bajada; el eNB tiene que pedir al MME que los
# libere, y los demás no enterarse.
# SUCESO: algo que le pasa al MME. cierra|aborta: se cae 3 s (con SHUTDOWN o de golpe) al acabar la primera conexión;
# cierradentro|abortadentro: con el primer módem dentro; el eNB tiene que liberarlo. reset|resetuno: manda un Reset en vez de
# liberar al primer módem. tarde: el MME arranca 15 s después que el eNB. rechaza: contesta al primer S1 Setup que vuelva en 1 s.
# error: manda un Error Indication. nuevo: el NAS de bajada lleva un elemento que el eNB no conoce. Los que se caen o
# reinician, con MODEMS=2 y SEPARA=15000: el segundo módem llega con todo ya en orden y tiene que completar su intercambio.
# SNR (los dos sentidos), SNR_UL, SNR_DL (dB por tono de 15 kHz), CFO (Hz, en la subida), DOPPLER (Hz): canal con ruido,
# desfase y desvanecimiento; con cualquiera de ellas el módem repite lo que se pierde y el veredicto es otro: que el eNB no
# se salga de la norma y que lo que llega, llegue entero. SEMILLA_CANAL: otra tirada. Para medir, tools/ue-canal.py.
# CORTE=n (con SNR): en cada acceso, n ms sin señal en los dos sentidos justo al empezar los datos de bajada.
# BIBLIOTECA: el módem ya compilado (liboai_device.so), para no hacerlo en cada pasada.
# HERRAMIENTAS: imagen con g++ y python si IMAGEN es la de ejecución.
set -euo pipefail
cd "$(dirname "$0")/.."
IMG=${1:?imagen}; SALIDA=${2:?directorio de salida}; CASO=${3:-normal}
HERR=${HERRAMIENTAS:-$IMG}
case $CASO in
  normal) FALLO= ;;
  nack|nackdl|rlcmalo|rrcmalo|rrcantes|mudo|desfase) FALLO=$CASO ;;
  sinack) FALLO=$CASO; TURNO_SIN_ACK=${TURNO_SIN_ACK:-1} ;;
  sordodl) FALLO=$CASO; NAS_BAJADA=${NAS_BAJADA:-1400} ;;   # hace falta más de un bloque de datos
  *) echo "caso desconocido: $CASO" >&2; exit 64 ;;
esac
CANAL=${SNR:-}${SNR_UL:-}${SNR_DL:-}${CFO:-}${DOPPLER:-}
[[ -z $CANAL ]] || UL_RECEPTOR=${UL_RECEPTOR:-nuevo}   # con "ambos", los ACK los decide el heredado
case ${PRB:-25} in
  25) PRB=25; CENTRO=929992500; RECEPTOR=${UL_RECEPTOR:-ambos} ;;
  6) CENTRO=931342500; RECEPTOR=${UL_RECEPTOR:-nuevo} ;;
  *) echo "PRB debe ser 6 o 25" >&2; exit 64 ;;
esac
[[ ${DESAPARECEN:-0} == 0 ]] || PLAZO=${PLAZO:-90000}
if [[ ${REPOSO:-0} != 0 ]]; then LIBERAR=0; PLAZO=${PLAZO:-90000}; fi
mkdir -p "$SALIDA"
SALIDA=$(cd "$SALIDA" && pwd)
rm -f "$SALIDA"/ue*.log "$SALIDA"/mme.log "$SALIDA"/enb.log "$SALIDA"/asan.*

# La configuración de campo (como tools/e1-oraculo-dl.sh), con el MME de prueba
sed -e 's/@BAND@/8/' -e 's/@UL_OFFSET@/-45000000/' -e 's/@TX_GAIN@/0/' -e 's/@MCC@/999/' -e 's/@MNC@/70/' \
    -e "s/@N_RB_DL@/$PRB/" -e "s/929992500L/${CENTRO}L/" -e 's/@MME_IP@/127.0.0.2/' -e 's#@ENB_IP@#127.0.0.1#g' \
    config/enb.fix21.conf.tmpl > "$SALIDA/enb.conf"
if [[ ${G_CSS:-16} != 16 ]]; then
  sed -i -E -e "s/(npdcch_StartSF_CSS_RA *= *)16/\1$G_CSS/" -e "s/(rach_raResponseWindowSize_NB *= *)2/\1$(( 32 / G_CSS ))/" \
      -e "s/(rach_macContentionResolutionTimer_NB *= *)4/\1$(( 64 / G_CSS ))/" "$SALIDA/enb.conf"
fi
EN_NPRACH=; [[ ${UL_EN_NPRACH:-0} == 0 ]] || EN_NPRACH=' ul_en_nprach = true;'
[[ ${UL_ADAPTATIVA:-0} == 0 ]] || EN_NPRACH+=' ul_adaptativa = true;'
[[ ${TURNO_SIN_ACK:-0} == 0 ]] || EN_NPRACH+=' turno_sin_ack = true;'
[[ -z ${MSG3_MCS:-} ]] || EN_NPRACH+=" msg3_mcs = $MSG3_MCS;"
[[ -z ${AJUSTES:-} ]] || EN_NPRACH+=" $AJUSTES"
printf '\nNB_IoT_ajustes = { ul_receptor = "%s";%s };\n' "$RECEPTOR" "$EN_NPRACH" >> "$SALIDA/enb.conf"

if [[ -n ${BIBLIOTECA:-} ]]; then cp "$BIBLIOTECA" "$SALIDA/liboai_device.so"
else docker run --rm --network none -v "$PWD/nb:/nb:ro" --entrypoint bash "$HERR" -ec '
  g++ -std=c++20 -O3 -march=haswell -Wall -Wextra -shared -fPIC -Wl,-Bsymbolic -I/opt/oai/targets/ARCH/COMMON \
      /nb/sim/ue_simulado.cpp -o /tmp/ue.so
  cat /tmp/ue.so' > "$SALIDA/liboai_device.so"
fi
test -s "$SALIDA/liboai_device.so"

MME=$(docker run -d --rm --network none -v "$SALIDA:/captura" -v "$PWD/tools/mme-minimo:/mme:ro" \
      --entrypoint python3 "$HERR" /mme/mme_nas.py 127.0.0.2 /captura/mme.log "${NAS_BAJADA:-0}" "${LIBERAR:-1}" \
      $([[ ${ICS:-0} == 0 ]] && echo no || echo ics) ${SUCESO:-})
trap 'docker stop -t 1 "$MME" >/dev/null 2>&1 || true' EXIT
sleep 1
if [[ -z ${HERRAMIENTAS:-} ]]; then
  ARRANQUE=(--entrypoint bash "$IMG" -ec "cd /opt/oai/cmake_targets/lte_build_oai/build
    ln -sf /captura/liboai_device.so liboai_device.so
    timeout -s INT ${SEG:-300} ./lte-softmodem -O /captura/enb.conf -S > /captura/enb.log 2>&1 || true
    chmod -f a+r /captura/asan.* || true")
else
  ARRANQUE=(-v "$SALIDA/liboai_device.so:/opt/nextgenbiot/liboai_device.so:ro" --entrypoint bash "$IMG" -ec
    "timeout -s INT ${SEG:-300} /opt/nextgenbiot/lte-softmodem -O /captura/enb.conf -S > /captura/enb.log 2>&1 || true")
fi
docker run --rm --network "container:$MME" --cap-add SYS_NICE --cap-add IPC_LOCK --ulimit memlock=-1:-1 \
  -v "$SALIDA:/captura" -e NB_CAPTURA_DIR=/captura -e NB_UE_FALLO="$FALLO" -e NB_UE_RETARDO="${RETARDO:-0}" \
  -e NB_UE_SEMILLA="${SEMILLA:-0}" -e NB_UE_PLAZO="${PLAZO:-40000}" -e NB_UE_RITMO_US="${RITMO_US:-1000}" \
  -e NB_UE_NAS="${NAS_SUBIDA:-0}" -e NB_UE_LIBERACION="${LIBERAR:-1}" -e NB_UE_VECES="${VECES:-1}" \
  -e NB_UE_REPOSO="${REPOSO:-0}" -e NB_UE_NDI_RAR="${NDI_RAR:-0}" \
  -e NB_UE_CAUSA="${CAUSA:--1}" -e NB_UE_STMSI="${STMSI:-0}" -e NB_UE_ESM="${ESM:-0}" -e NB_UE_GUMMEI="${GUMMEI:-0}" -e NB_UE_PIERDE="${PIERDE:-0}" -e NB_UE_G_CSS="${G_CSS:-16}" \
  -e NB_UE_MODEMS="${MODEMS:-1}" -e NB_UE_DESAPARECEN="${DESAPARECEN:-0}" -e NB_UE_SEPARA="${SEPARA:-320}" -e NB_UE_RLC_MALO="${RLC_MALO:-0}" \
  -e NB_UE_SNR_UL="${SNR_UL:-${SNR:-}}" -e NB_UE_SNR_DL="${SNR_DL:-${SNR:-}}" -e NB_UE_CFO="${CFO:-}" \
  -e NB_UE_CORTE="${CORTE:-0}" -e NB_UE_DOPPLER="${DOPPLER:-}" -e NB_UE_SEMILLA_CANAL="${SEMILLA_CANAL:-1}" "${ARRANQUE[@]}"

# Veredicto
if compgen -G "$SALIDA/asan.*" >/dev/null; then   # imagen de docker/asan
  echo "FALLA: $(grep -h -m1 '^SUMMARY' "$SALIDA"/asan.*) (informe en $SALIDA)" >&2; exit 1
fi
LOG="$SALIDA/ue.log"; MLOG="$SALIDA/mme.log"
test -s "$LOG" || { echo "FALLA: el UE no llegó a arrancar (ver $SALIDA/enb.log)" >&2; tail -n 5 "$SALIDA/enb.log" >&2; exit 1; }
mal=0
falla() { echo "  FALLA: $*"; mal=1; }
hito() { grep -q " HITO $1\$" "$LOG"; }
# nas <etiqueta del registro del UE> <etiqueta del MME>: los NAS enviados llegaron byte a byte, todos y en orden
nas() {
  local enviado llegado
  enviado=$(sed -n "s/.* $1: \([0-9a-f]*\)\$/\1/p" "$LOG")
  llegado=$(sed -n "s/.* $2 \([0-9a-f]*\)\$/\1/p" "$MLOG")
  [[ ${ESM:-0} == 0 ]] || { [[ $2 != INITIAL_UE_NAS || $enviado == *0201d011d1 ]] || falla "el UE no pidió la información ESM"; enviado=${enviado/%0201d011d1/0201d011d0}; }
  [[ -n $enviado && $enviado == "$llegado" ]] || falla "$2: enviado '$enviado', llegado '$llegado'"
}
echo "caso $CASO, PRB $PRB, receptor $RECEPTOR"
if [[ -n $CANAL ]]; then   # no se exige que cada acceso acabe: eso es lo que mide tools/ue-canal.py
  grep -q '^RESULTADO' "$LOG" || falla "el UE no terminó"
  ! grep -a -q 'Exiting execution\|Assertion' "$SALIDA/enb.log" || falla "el eNB se paró"
  enteros() {   # enteros <qué> <registro y patrón de lo recibido> <registro y patrón de lo enviado>
    local ajenos
    ajenos=$(comm -23 <(sed -n "s/.* $3 *\([0-9a-f]*\)\$/\1/p" "$2" | sort -u) <(cat "${@:5}" | sed -n "s/.* $4 *\([0-9a-f]*\)\( enviado\)*\$/\1/p" | sort -u))
    [[ -z $ajenos ]] || falla "$1 que nadie mandó: $(head -n1 <<< "$ajenos")"
  }
  for l in "$SALIDA"/ue*.log; do
    ! grep -q ' ERROR ' "$l" || falla "$(basename "$l"): $(grep -c ' ERROR ' "$l") errores del eNB; el primero: $(grep -m1 ' ERROR ' "$l")"
    enteros "NAS de bajada" "$l" 'NAS de bajada:' DOWNLINK_NAS "$MLOG"
  done
  enteros "NAS inicial" "$MLOG" INITIAL_UE_NAS 'NAS de subida (Msg5):' "$SALIDA"/ue*.log
  enteros "NAS de subida" "$MLOG" UPLINK_NAS 'NAS de subida:' "$SALIDA"/ue*.log
  ! grep -q ' ERROR ' "$MLOG" || falla "el MME anotó errores: $(grep -m1 ' ERROR ' "$MLOG" | cut -d' ' -f2-)"
  echo "accesos: $(cat "$SALIDA"/ue*.log | grep -c ' RESUMEN ' || true); completos: $(cat "$SALIDA"/ue*.log | grep -c ' RESUMEN .* ok=1 ' || true)"
  if (( mal )); then echo FALLA; exit 1; fi
  echo PASA; exit 0
fi
if (( ${MODEMS:-1} > 1 )); then
  for (( k = 1; k <= MODEMS; k++ )); do
    LOG="$SALIDA/ue$( (( k > 1 )) && echo "$k" || true ).log"
    resto="NAS_SUBIDA RLC_ACK_NAS RELEASE"; (( k > ${DESAPARECEN:-0} )) || resto=APAGADO
    for h in PREAMBULO RAR MSG3 CR_OK MSG4 ACK_MSG4 MSG5 RLC_ACK_MSG5 NAS_BAJADA $resto; do
      hito $h || falla "módem $k: falta el hito $h"
    done
    # Repetir el preámbulo es normal si entran más a la vez de los que caben en un RAR
    otra=$(grep -c ' ERROR sin RAR: se repite el preámbulo' "$LOG" || true)
    (( otra == 0 )) || echo "  módem $k: repitió el preámbulo $otra veces"
    errores=$(grep ' ERROR ' "$LOG" | grep -v 'sin RAR: se repite' || true)
    [[ -z $errores ]] || falla "módem $k: $(head -n1 <<< "$errores" | cut -c22-)"
    nas=$(sed -n 's/.* NAS de subida (Msg5): \([0-9a-f]*\)$/\1/p' "$LOG")
    [[ -n $nas ]] && grep -q "INITIAL_UE_NAS $nas\$" "$MLOG" || falla "módem $k: su NAS no llegó entero al MME"
    [[ $(sed -n 's/.* NAS de bajada: \([0-9a-f]*\)$/\1/p' "$LOG") == "$(sed -n 's/.* DOWNLINK_NAS \([0-9a-f]*\) enviado$/\1/p' "$MLOG" | head -n1)" ]] ||
      falla "módem $k: el NAS de bajada no es el del MME"
  done
  for m in "INITIAL_UE_NAS $MODEMS" "UPLINK_NAS $(( MODEMS - ${DESAPARECEN:-0} ))" "UE_CONTEXT_RELEASE_COMPLETE $MODEMS" \
           "UE_CONTEXT_RELEASE_REQUEST ${DESAPARECEN:-0}" "RESET_ACKNOWLEDGE $(( $([[ ${SUCESO:-} == reset* ]] && echo 1 || echo 0) ))"; do
    # al módem que estaba dentro lo libera el eNB por su cuenta: el MME ya no lo conoce
    case ${SUCESO:-} in *dentro|reset*) [[ $m != UE_CONTEXT_RELEASE_COMPLETE* ]] || m="UE_CONTEXT_RELEASE_COMPLETE $(( MODEMS - 1 ))" ;; esac
    n=$(grep -c " ${m% *}" "$MLOG" || true)
    (( n == ${m##* } )) || falla "en el MME, ${m% *}: $n de ${m##* }"
  done
  ! grep -q ' ERROR ' "$MLOG" || falla "el MME anotó errores: $(grep -m1 ' ERROR ' "$MLOG" | cut -d' ' -f2-)"
  if (( mal )); then echo FALLA; exit 1; fi
  echo PASA; exit 0
fi
grep '^RESULTADO' "$LOG" || falla "el UE no terminó"
case $CASO in
  normal|nack|nackdl|sordodl|sinack|rlcmalo|rrcmalo|rrcantes)
    hitos=(PREAMBULO RAR MSG3 CR_OK MSG4 ACK_MSG4 MSG5 RLC_ACK_MSG5 NAS_BAJADA)
    # con LIBERAR=2 la liberación llega detrás del NAS de bajada y el UE ya no contesta
    [[ ${LIBERAR:-1} == 2 ]] || hitos+=(NAS_SUBIDA RLC_ACK_NAS)
    case ${REPOSO:-0} in
      1) hitos+=(DATOS_EN_REPOSO) ;;
      2) hitos+=(DATOS_EN_BAJADA) ;;
    esac
    [[ ${REPOSO:-0} == 0 ]] || hitos+=(RA_CONECTADO RAR_CONECTADO MSG3_CRNTI CONTENCION_OK NAS_TRAS_REPOSO RLC_ACK_TRAS_REPOSO)
    for (( k = 1; k <= ${VECES:-1}; k++ )); do
      sufijo=; (( k > 1 )) && sufijo="#$k"
      for h in "${hitos[@]}"; do
        hito "$h$sufijo" || falla "falta el hito $h$sufijo"
      done
      if [[ ${LIBERAR:-1} != 0 ]]; then hito "RELEASE$sufijo" || falla "no llegó el RRCConnectionRelease-NB (acceso $k)"; fi
    done
    nas 'NAS de subida (Msg5)' INITIAL_UE_NAS
    # identidad y causa de cada conexión (TS 36.413 9.2.1.3a; la causa de datos excepcionales no existe en la versión 10)
    causas=(mt-Access mo-Signalling mo-Data mo-Data delay-TolerantAccess mo-Data mo-Data mo-Data)
    case ${GUMMEI:-0} in 0) g=no ;; *) g=99f90780015a ;; esac
    esperada=$(sed -n 's/.* IDENTIDAD //p' "$LOG" | sed -e 's/^s-tmsi /s-tmsi=/' -e 's/^aleatoria/s-tmsi=no/' \
               -e "s/^/causa=${causas[${CAUSA:-1}]} /" -e "s/\$/ gummei=$g/")
    llegada=$(sed -n 's/.* IDENTIDAD //p' "$MLOG")
    [[ $esperada == "$llegada" ]] || falla "identidad en el MME: esperada '$esperada', llegada '$llegada'"
    if [[ ${ICS:-0} == 1 ]]; then
      grep -a -q 'CP-CIoT: NAS del Initial Context Setup' "$SALIDA/enb.log" || falla "el NAS no vino en el Initial Context Setup"
      (( $(grep -c 'INITIAL_CONTEXT_SETUP_RESPONSE' "$MLOG") == ${VECES:-1} )) || falla "falta algún Initial Context Setup Response"
    fi
    [[ ${LIBERAR:-1} == 2 ]] || nas 'NAS de subida' UPLINK_NAS
    enviado=$(sed -n 's/.* DOWNLINK_NAS \([0-9a-f]*\) enviado$/\1/p' "$MLOG")
    llegado=$(sed -n 's/.* NAS de bajada: \([0-9a-f]*\)$/\1/p' "$LOG")
    [[ -n $enviado && $enviado == "$llegado" ]] || falla "NAS de bajada: enviado '$enviado', llegado '$llegado'"
    if [[ ${LIBERAR:-1} != 0 ]]; then
      (( $(grep -c 'UE_CONTEXT_RELEASE_COMPLETE' "$MLOG") == ${VECES:-1} )) || falla "falta algún UE Context Release Complete"
      # el eNB deja de dar turnos cuando el módem confirma la liberación
      # (con PIERDE puede perderse esa última subida: entonces la cierra sin ella)
      cierre='confirmada por el modem'; [[ ${PIERDE:-0} == 0 ]] || cierre='confirmada por el modem\|entregada; no llega su estado RLC'
      (( $(grep -a -c "conexion liberada ($cierre)" "$SALIDA/enb.log") == ${VECES:-1} )) ||
        falla "el eNB no dio por confirmada la liberación"
      sobran=$(awk '/conexion liberada/{f=1} /Receive MSG3/{f=0} f && /DCI N0 content|DCI N1 PDU content/{n++} END{print n+0}' "$SALIDA/enb.log")
      (( sobran == 0 )) || falla "$sobran concesiones después de liberar"
    fi
    if [[ $CASO == nack ]]; then
      grep -q ' NACK en ' "$LOG" || falla "no se llegó a rechazar el Msg4"
      (( $(grep -c ' RRCConnectionSetup-NB: ' "$LOG") >= 2 )) || falla "el Msg4 no se repitió"
    fi
    if [[ $CASO == sinack ]]; then
      grep -a -q 'estaba conectado, se perdio el ACK del Msg4' "$SALIDA/enb.log" || falla "el eNB no se dio cuenta de que estaba conectado"
      (( $(grep -c ' preámbulo en la subtrama ' "$LOG") == ${VECES:-1} )) || falla "hizo falta otro preámbulo"
    fi
    if [[ $CASO == nackdl ]]; then
      grep -q ' NACK a los primeros datos' "$LOG" || falla "no se llegaron a rechazar datos de bajada"
      grep -a -q 'Datos de bajada: NACK' "$SALIDA/enb.log" || falla "el eNB no anotó el NACK"
    fi
    if [[ $CASO == rlcmalo ]]; then
      for k in $( (( ${RLC_MALO:-0} )) && echo "$RLC_MALO" || echo 1 2 3 4 5 6 ); do
        grep -q " rlcmalo $k: " "$LOG" || falla "no se llegó a enviar la PDU mala $k"
      done
      descartes=$(grep -a -c 'PDU RLC descartada' "$SALIDA/enb.log" || true)
      (( descartes >= $( (( ${RLC_MALO:-0} )) && echo 1 || echo 6 ) )) || falla "el eNB solo descartó $descartes PDU malas"
    fi
    if [[ $CASO == rrcmalo || $CASO == rrcantes ]]; then
      n=7; [[ $CASO == rrcantes ]] && n=3
      (( $(grep -c ' RRC que no toca: ' "$LOG") == n * ${VECES:-1} )) || falla "no se enviaron todos los mensajes RRC que no tocan"
      if [[ ${ICS:-0} == 0 ]] && grep -q INITIAL_CONTEXT_SETUP_RESPONSE "$MLOG"; then falla "el eNB contestó un Initial Context Setup que nadie pidió"; fi
      ! grep -q 'RRC DL-DCCH de tipo' "$LOG" || falla "el eNB mandó un mensaje RRC que no toca"
    fi
    if [[ $CASO == sordodl ]]; then
      grep -q ' sordodl: este bloque no se oye' "$LOG" || falla "no se llegó a perder ningún bloque de bajada"
      grep -a -q 'Datos de bajada: NACK' "$SALIDA/enb.log" || falla "el eNB no anotó la falta de respuesta"
    fi
    ;;
  mudo|desfase)
    hito RAR || falla "falta el hito RAR"
    ! hito MSG4 || falla "hubo Msg4 sin que el Msg3 llegara bien"
    ! grep -q INITIAL_UE "$MLOG" || falla "el MME recibió un Initial UE Message"
    ;;
esac
if grep -q ' ERROR ' "$MLOG"; then falla "el MME anotó errores: $(grep -m1 ' ERROR ' "$MLOG" | cut -d' ' -f2-)"; fi
errores=$(grep -c ' ERROR ' "$LOG" || true)
if [[ ${NDI_RAR:-0} == 1 ]]; then
  fallidos=$(grep -c ' ERROR sin resolución de la contención' "$LOG" || true)
  (( fallidos == 1 )) || falla "se esperaba un acceso fallido antes del bueno, hubo $fallidos"
  errores=$(( errores - fallidos ))
fi
if [[ $CASO == normal || $CASO == nack* || $CASO == sordodl || $CASO == rlcmalo || $CASO == rrc* ]]; then (( errores == 0 )) || falla "$errores errores en el UE"; fi
printf '  subidas recibidas por el eNB: %s\n' "$(grep -c 'SUBIDA recibida' "$SALIDA/enb.log" || true)"
printf '  receptor nuevo/heredado: %s\n' "$(grep -o 'recibidos hasta ahora: nuevo [0-9]*, heredado [0-9]*' "$SALIDA/enb.log" | tail -n1 || true)"
grep ' ERROR ' "$LOG" | head -n 8 || true
if (( mal )); then echo FALLA; exit 1; fi
echo PASA
