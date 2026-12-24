#!/usr/bin/env bash
# Batería del UE simulado (docs/ue-simulado.md): todos los casos, uno tras otro.
#   tools/ue-bateria.sh IMAGEN SALIDA [25|6] [caso[:VAR=v,...] ...]
# Sin casos, los de la lista. Las variables de tools/ue-simulado.sh puestas en el entorno (HERRAMIENTAS, RITMO_US,
# SEG...) valen para todos. PROCESOS=n pasa n casos a la vez (1): cada uno va en su contenedor y con su red. Tiene que pasar todo; los tres de mensaje demasiado largo, con un rechazo limpio: el caso
# falla, pero el eNB ni cae ni deja informe de AddressSanitizer.
set -uo pipefail
cd "$(dirname "$0")/.."
IMG=${1:?imagen}; SALIDA=${2:?directorio de salida}; PRB=${3:-25}
shift $(( $# < 3 ? $# : 3 ))
casos=("$@")
DOS=MODEMS=2,SEPARA=15000,PLAZO=60000   # el segundo módem llega cuando el MME ya ha vuelto
(( ${#casos[@]} )) || casos=(
  normal nack nackdl sordodl sinack sinack:G_CSS=4,VECES=2 nack:TURNO_SIN_ACK=1 rlcmalo rrcmalo rrcantes mudo desfase
  normal:VECES=3 normal:NAS_BAJADA=1400 normal:NAS_BAJADA=1596 normal:LIBERAR=2,NAS_BAJADA=1400
  normal:NAS_SUBIDA=1000 normal:NAS_SUBIDA=3000 normal:PIERDE=3,NAS_SUBIDA=3000 normal:PIERDE=2,VECES=2
  normal:REPOSO=1 normal:REPOSO=1,VECES=2 normal:REPOSO=1,NDI_RAR=1 normal:REPOSO=2,NAS_BAJADA=1400
  normal:ICS=1 normal:ICS=1,VECES=2 normal:ICS=1,VECES=2,LIBERAR=0 normal:ICS=1,NAS_BAJADA=1400
  normal:CAUSA=0 normal:CAUSA=3 normal:CAUSA=4 normal:CAUSA=7 normal:STMSI=1,VECES=3
  normal:STMSI=2,VECES=2,GUMMEI=1 normal:GUMMEI=2 rrcmalo:VECES=2
  normal:MODEMS=2,SEPARA=0 normal:MODEMS=4 normal:MODEMS=4,SEPARA=0 normal:MODEMS=3,DESAPARECEN=1
  normal:ESM=1 normal:SUCESO=tarde normal:SUCESO=rechaza normal:SUCESO=error normal:SUCESO=nuevo
  normal:SUCESO=cierra,$DOS normal:SUCESO=aborta,$DOS normal:SUCESO=cierradentro,$DOS normal:SUCESO=abortadentro,$DOS
  normal:SUCESO=reset,$DOS normal:SUCESO=resetuno,$DOS
  normal:NAS_BAJADA=4000 normal:NAS_SUBIDA=9010 normal:ICS=1,NAS_BAJADA=4000
)
mkdir -p "$SALIDA"
uno() {
  local c=$1 mal=0
  nombre=${c%%:*}; vars=
  [[ $c == *:* ]] && vars=${c#*:}
  dir=$SALIDA/prb$PRB-${c//[:=,]/_}
  mkdir -p "$dir"
  rm -f "$dir"/ue.log "$dir"/enb.log "$dir"/asan.*   # que no cuente lo de una pasada anterior
  # shellcheck disable=SC2086
  env PRB="$PRB" ${vars//,/ } tools/ue-simulado.sh "$IMG" "$dir" "$nombre" > "$dir/salida.txt" 2>&1
  estado=$?
  caida=0
  grep -a -q 'Exiting execution\|Assertion\|dumped core\|Segmentation' "$dir/enb.log" 2>/dev/null && caida=1
  compgen -G "$dir/asan.*" >/dev/null && caida=1
  case $vars in
    NAS_BAJADA=4000|NAS_SUBIDA=9010|ICS=1,NAS_BAJADA=4000)
      if (( estado && !caida )) && grep -q ' HITO MSG4$' "$dir/ue.log" 2>/dev/null; then echo "PASA  $c (rechazo esperado)"
      else echo "FALLA $c (se esperaba un rechazo limpio; ver $dir)"; mal=1; fi ;;
    *)
      if (( !estado && !caida )); then echo "PASA  $c"
      else echo "FALLA $c (ver $dir)"; mal=1; fi ;;
  esac
  return $mal
}
mal=0
for c in "${casos[@]}"; do
  while (( $(jobs -rp | wc -l) >= ${PROCESOS:-1} )); do sleep 0.2; done
  uno "$c" > "$SALIDA/prb$PRB-${c//[:=,]/_}.veredicto" &
done
wait
for c in "${casos[@]}"; do
  cat "$SALIDA/prb$PRB-${c//[:=,]/_}.veredicto"
  grep -q '^PASA' "$SALIDA/prb$PRB-${c//[:=,]/_}.veredicto" || mal=1
done
if (( mal )); then echo "BATERÍA CON FALLOS (PRB $PRB)"; exit 1; fi
echo "BATERÍA COMPLETA (PRB $PRB): ${#casos[@]} casos"
