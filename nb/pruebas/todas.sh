#!/usr/bin/env bash
# Las pruebas que no necesitan módem simulado ni radio, varias a la vez. Es lo que pasa en cada construcción (docker/e3a).
#   nb/pruebas/todas.sh [NOMBRE...]     sin nombres, todas. PROCESOS=6; SALIDA: carpeta donde queda todo (si no, se borra)
# Las del eNB (sib1 lector exactitud bajada planificador x300) se lanzan desde la carpeta donde está compilado. Las demás solo piden
# g++ >= 10 y, config, libconfig: nb/pruebas/todas.sh rlc mac rrc s1ap control nas config radio subida concesion
set -uo pipefail
NB=$(cd "$(dirname "$0")/.." && pwd)
ENB=$NB/../enb; [[ -d $ENB ]] || ENB=$NB/../oai               # en la imagen de compilación, /opt/oai
P=$NB/pruebas; N=$ENB/tests/narrowcast
AVISOS="-Wall -Wextra -Werror"
VIGILADA="-std=c++20 -O1 -g -fsanitize=address,undefined $AVISOS"
RAPIDA="-std=c++20 -O3 -march=haswell -ffast-math $AVISOS"

una() {
  local x=$SALIDA/$1
  case $1 in
    rlc) g++ $VIGILADA "$P/rlc.cpp" -o "$x" && "$x" ;;
    mac) g++ $VIGILADA -Wno-missing-field-initializers "$P/mac.cpp" -o "$x" && "$x" ;;
    rrc) g++ $VIGILADA "$P/rrc.cpp" "$NB/rrc/nb_rrc.cpp" -o "$x" && "$x" ;;
    s1ap) g++ $VIGILADA "$P/s1ap.cpp" "$NB/s1ap/nb_s1ap.cpp" -o "$x" && "$x" ;;
    control) g++ $VIGILADA -Wno-missing-field-initializers $(printf -- "-I%s " "$NB"/{control,registro,config,mac,rrc,s1ap} "$ENB"/{common/utils,openair2/RRC/NB,openair3/S1AP}) \
      "$P/control.cpp" "$NB"/{control/nb_control,registro/nb_registro,rrc/nb_rrc,s1ap/nb_s1ap}.cpp -pthread -o "$x" && "$x" ;;
    nas) g++ $VIGILADA -O2 -march=haswell "$P/nas.cpp" -o "$x" && "$x" ;;
    config) gcc $AVISOS -c "$ENB/common/utils/nb_ajustes.c" -o "$x.o" \
      && g++ $VIGILADA -I"$ENB/common/utils" "$P/config.cpp" "$NB/config/nb_config.cpp" "$x.o" -lconfig -o "$x" \
      && "$x" "$NB/../config/enb.fix21.conf.tmpl" ;;
    radio) g++ $VIGILADA -O2 -mavx2 -ffp-contract=off -I"$NB/radio" -I"$NB/mac" -I"$NB/phy/dl" -I"$NB/phy/ul" "$P/radio.cpp" \
      "$NB/radio/nb_radio.cpp" "$NB/phy/dl/nb_dl.cpp" "$NB/phy/ul/nb_ul.cpp" -o "$x" && "$x" ;;
    subida | concesion) g++ $RAPIDA "$P/$1.cpp" "$NB/phy/ul/nb_ul.cpp" -o "$x" && "$x" ;;
    x300) g++ -std=c++17 -O2 -Wall -Werror "$N/x300_start.cpp" -luhd -o "$x" && "$x" ;;
    sib1) ./narrowcast_sib1 ;;
    lector) g++ -std=c++11 $AVISOS "$N/x300.cpp" -o "$x" && "$x" ;;
    exactitud | bajada | planificador) python3 "$N/$1.py" ;;
    *) echo "no hay prueba «$1»"; return 1 ;;
  esac
}

if [[ ${1:-} == --una ]]; then
  una "$2" > "$SALIDA/$2.txt" 2>&1 && r=PASA || r=FALLA
  printf '%s %s (%d s): %s\n' "$r" "$2" "$SECONDS" "$(grep -v '^ *$' "$SALIDA/$2.txt" | tail -n 1 | cut -c1-200)"
  [[ $r == PASA ]] || { tail -n 60 "$SALIDA/$2.txt"; exit 1; }
  exit 0
fi
(( $# )) || set -- rlc mac rrc nas planificador bajada exactitud radio subida s1ap control concesion config lector x300 sib1   # las largas, antes
export SALIDA=${SALIDA:-}
if [[ -z $SALIDA ]]; then SALIDA=$(mktemp -d); trap 'rm -rf "$SALIDA"' EXIT; else mkdir -p "$SALIDA"; fi
printf '%s\n' "$@" | xargs -P "${PROCESOS:-6}" -I{} bash "$0" --una {} || { echo "PRUEBAS CON FALLOS"; exit 1; }
echo "TODAS LAS PRUEBAS BIEN ($#, en $SECONDS s)"
