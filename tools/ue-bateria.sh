#!/usr/bin/env bash
# Batería del UE simulado (docs/ue-simulado.md): todos los casos, uno tras otro.
#   tools/ue-bateria.sh IMAGEN SALIDA [25|6] [caso[:VAR=v,...] ...]
# Sin casos, los de la lista. Las variables de tools/ue-simulado.sh puestas en el entorno (HERRAMIENTAS, RITMO_US,
# SEG...) valen para todos. Tiene que pasar todo; los tres de mensaje demasiado largo, con un rechazo limpio: el caso
# falla, pero el eNB ni cae ni deja informe de AddressSanitizer.
set -uo pipefail
cd "$(dirname "$0")/.."
IMG=${1:?imagen}; SALIDA=${2:?directorio de salida}; PRB=${3:-25}
shift $(( $# < 3 ? $# : 3 ))
casos=("$@")
(( ${#casos[@]} )) || casos=(
  normal nack nackdl sordodl rlcmalo mudo desfase
  normal:VECES=3 normal:NAS_BAJADA=1400 normal:NAS_BAJADA=1596 normal:LIBERAR=2,NAS_BAJADA=1400
  normal:NAS_SUBIDA=1000 normal:NAS_SUBIDA=3000
  normal:REPOSO=1 normal:REPOSO=1,VECES=2 normal:REPOSO=1,NDI_RAR=1 normal:REPOSO=2,NAS_BAJADA=1400
  normal:ICS=1 normal:ICS=1,VECES=2 normal:ICS=1,VECES=2,LIBERAR=0 normal:ICS=1,NAS_BAJADA=1400
  normal:NAS_BAJADA=4000 normal:NAS_SUBIDA=9010 normal:ICS=1,NAS_BAJADA=4000
)
mkdir -p "$SALIDA"
mal=0
for c in "${casos[@]}"; do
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
done
if (( mal )); then echo "BATERÍA CON FALLOS (PRB $PRB)"; exit 1; fi
echo "BATERÍA COMPLETA (PRB $PRB): ${#casos[@]} casos"
