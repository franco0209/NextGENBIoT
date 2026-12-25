#!/usr/bin/env bash
# nextGeNBIot en la PC del laboratorio, sobre los scripts de campo de Narrowcast-NB, que no se modifican (docs/sesion-campo.md).
#
#   campo/nextgen.sh instalar CARPETA      carga las imágenes del kit. No toca nada de lo que ya hay
#   campo/nextgen.sh fpga [4.10|3.15]      dice qué FPGA lleva el X300; con un número, la graba (pide confirmación)
#   campo/nextgen.sh nucleo nuevo|anterior pone nuestro Open5GS entero, o el del 16-12. Los abonados no se tocan
#   campo/nextgen.sh ajustes [N]           pone el perfil N de campo/ajustes; sin número, los enseña
#   campo/nextgen.sh comprobar             repasa todo lo anterior. No emite
#   campo/nextgen.sh barrido               escucha la portadora y dice si está libre. No emite
#   campo/nextgen.sh emitir                sesión de 120 s con las barreras de siempre (scripts/campo/fix21.sh). EMITE
#   campo/nextgen.sh ping                  en otra terminal: hace ping al módem cada vez que el eNB lo duerme
#   campo/nextgen.sh informe [CARPETA]     hasta dónde llegó la última sesión, o la que se diga
#
# NB_LAB: la copia de Narrowcast-NB, si no está en ~/Documentos/Narrowcast-NB
set -euo pipefail
AQUI=$(cd "$(dirname "$0")" && pwd)
yo() { bash "$AQUI/nextgen.sh" "$@"; }   # el guion cambia de carpeta y, en un USB, puede no ser ejecutable
LAB=${NB_LAB:-$HOME/Documentos/Narrowcast-NB}
IMAGEN=${NEXTGEN_IMAGEN:-nextgenbiot/campo:22.04}
MME=narrowcast-nb/open5gs
export FIX21_IMAGE=$IMAGEN NB_CP2=1 USRP_ADDR=${USRP_ADDR:-192.168.10.2}
falla() { echo "ERROR: $*" >&2; exit 1; }
hay() { docker image inspect "$1" >/dev/null 2>&1; }
ultima() { ls -dt data/campo/sesion-* 2>/dev/null | head -1 || true; }
id() { docker image inspect -f '{{.Id}}' "$1" 2>/dev/null; }
orden=${1:-}; shift || true
[[ -n $orden && $orden != -h && $orden != --help ]] || { sed -n '2,/^set /{/^set /d;s/^# \{0,1\}//;p}' "$0"; exit 0; }
[[ -f $LAB/compose.fix21.yaml ]] || falla "no encuentro Narrowcast-NB en $LAB. Ponerlo en NB_LAB"
cd "$LAB"

espera_mme() {   # hasta que atiende al eNB; si se le pide, también los datos
  for _ in {1..30}; do
    if [[ $(docker inspect -f '{{.State.Running}}' nb-mme 2>/dev/null) == true ]] && docker logs --since "$1" nb-mme 2>&1 | grep -q 's1ap_server()' &&
       { [[ ${2:-} != datos ]] || docker logs --since "$1" nb-mme 2>&1 | grep -q 'gtp_server() \[10.44.0.10\]:2152'; }; then return 0; fi
    sleep 1
  done
  docker logs --tail 15 nb-mme >&2
  falla "el MME no arranca bien"
}

case $orden in
  instalar)
    dir=${1:?falta la carpeta del kit}; dir=$(cd "$OLDPWD" && cd "$dir" && pwd)
    (cd "$dir" && sha256sum -c SHA256SUMS) || falla "algún archivo del kit está dañado: copiarlo otra vez"
    for f in enb-campo.tar.gz nucleo-nextgen.tar.gz; do docker load -i "$dir/$f"; done
    mkdir -p "$HOME/.nextgen-fpga"; cp "$dir"/fpga/*.bit "$HOME/.nextgen-fpga/"
    hay "$IMAGEN" && hay "$MME:campo-nextgen" || falla "falta alguna imagen"
    echo "Instalado. Lo siguiente: $0 fpga"
    ;;
  fpga)
    hay "$IMAGEN" || falla "falta $IMAGEN: $0 instalar CARPETA"
    if [[ -z ${1:-} ]]; then
      s=$(timeout 40 docker run --rm --network host --entrypoint uhd_usrp_probe "$IMAGEN" --args "addr=$USRP_ADDR" 2>&1) || true
      if grep -q 'Mboard:' <<< "$s"; then echo "La FPGA es la de UHD 4.10: lista para nextGeNBIot. $(grep -m1 -o 'Mboard:.*' <<< "$s")"
      elif grep -q 'compatibility number' <<< "$s"; then
        grep -oE 'Expected (FPGA|firmware) compatibility number.*' <<< "$s" | head -1 || true
        echo "Hay que grabarla: $0 fpga 4.10"; exit 2
      else tail -5 <<< "$s"; falla "el X300 no responde en $USRP_ADDR"; fi
      exit 0
    fi
    [[ $1 == 4.10 || $1 == 3.15 ]] || falla "4.10 (nextGeNBIot y Lain5G) o 3.15 (la imagen de OAI del 16-12)"
    bit=$HOME/.nextgen-fpga/x300-uhd-$1-HG.bit; [[ -f $bit ]] || falla "falta $bit: $0 instalar CARPETA"
    echo "Se va a grabar la FPGA del X300 $USRP_ADDR con la de UHD $1."
    [[ $1 == 4.10 ]] && echo "La imagen de OAI del 16-12 dejará de funcionar con él hasta volver a grabar la 3.15."
    echo "No apagar el X300 ni soltar el cable mientras graba. Tarda unos minutos."
    read -r -p "Escribir GRABAR para seguir: " si; [[ $si == GRABAR ]] || { echo "Cancelado."; exit 1; }
    docker run --rm --network host -v "$HOME/.nextgen-fpga:/fpga:ro" --entrypoint uhd_image_loader "$IMAGEN" \
      --args "type=x300,addr=$USRP_ADDR" --fpga-path "/fpga/${bit##*/}"
    echo "Grabada. Apagar y encender el X300, esperar 40 s y ejecutar: $0 fpga"
    ;;
  nucleo)
    hay "$MME:campo-nextgen" || falla "falta $MME:campo-nextgen: $0 instalar CARPETA"
    [[ ${1:-} == nuevo || ${1:-} == anterior ]] || falla "nucleo nuevo o nucleo anterior"
    # fix21.sh solo acepta sus dos etiquetas: se guardan las del 16-12 con otro nombre y se cambia a qué imagen apuntan
    for e in campo-cp2 campo-f290f6a; do
      if ! hay "$MME:$e-anterior" && hay "$MME:$e" && [[ $(id "$MME:$e") != "$(id "$MME:campo-nextgen")" ]]; then docker tag "$MME:$e" "$MME:$e-anterior"; fi
      if [[ $1 == nuevo ]]; then docker tag "$MME:campo-nextgen" "$MME:$e"
      else hay "$MME:$e-anterior" || falla "no está guardada la imagen $e del 16-12"; docker tag "$MME:$e-anterior" "$MME:$e"; fi
    done
    [[ $1 == anterior ]] || export OPEN5GS_IMAGE=$MME:campo-nextgen   # los otros cuatro servicios
    docker start nb-mongo >/dev/null || falla "no arranca nb-mongo, la base de los abonados. En Narrowcast-NB: docker compose up -d mongo subscriber-provisioner"
    scripts/campo/fix21.sh --nucleo
    if [[ $1 == nuevo ]]; then
      python3 - data/campo/mme.yaml <<'PY'
import sys
p = sys.argv[1]; s = open(p).read()
assert s.count("\n  gummei:") == 1 and "gtpu:" not in s, "mme.yaml no es el esperado"
open(p, "w").write(s.replace("\n  gummei:", "\n  gtpu:\n    server:\n      - address: 10.44.0.10\n  gummei:", 1))
PY
    fi
    dc=(docker compose -f compose.yaml -f compose.usrp-red.yaml -f compose.fix21.yaml -f compose.cp2.yaml)
    CAMPO_FIX21=1 "${dc[@]}" up -d --no-deps --no-build hss sgwc sgwu pgwc pgwu pcrf
    desde=$(date +%s); CAMPO_FIX21=1 "${dc[@]}" up -d --no-deps --no-build --force-recreate mme
    if [[ $1 == nuevo ]]; then espera_mme "$desde" datos; echo "Nuestro núcleo en marcha, con los datos por NAS."
    else espera_mme "$desde"; echo "Núcleo del 16-12 en marcha."; fi
    ;;
  ajustes)
    if [[ -z ${1:-} ]]; then
      for f in "$AQUI"/ajustes/*.conf; do echo "$(basename "$f" .conf | sed 's/-/  /'): $(grep -v '^// campo:' "$f" | sed -n '1s#^// ##p')"; done
      echo; if [[ -f data/nextgen.conf ]]; then echo "Puesto ahora:"; cat data/nextgen.conf; else echo "Puesto ahora: ninguno (valores por defecto)"; fi
      exit 0
    fi
    f=$(ls "$AQUI/ajustes/$1"-*.conf 2>/dev/null) || falla "no hay perfil $1"
    install -m 644 "$f" data/nextgen.conf; echo "Puesto: $(basename "$f")"
    ;;
  comprobar)
    mal=0; di() { if [[ $1 == 0 ]]; then echo "bien  $2"; else echo "MAL   $2"; mal=1; fi; }
    hay "$IMAGEN" && r=0 || r=1; di $r "imagen del eNB $IMAGEN"
    scripts/campo/fix21.sh >/dev/null && r=0 || r=1; di $r "compose de Narrowcast-NB"
    nuestros=0; marcha=0
    for s in mme hss sgwc sgwu pgwc pgwu pcrf; do
      e=$(docker inspect -f '{{.State.Running}} {{.Image}}' "nb-$s" 2>/dev/null) || true
      [[ $e == true* ]] && marcha=$((marcha + 1)); [[ $e == "true $(id "$MME:campo-nextgen")" ]] && nuestros=$((nuestros + 1))
    done
    (( marcha == 7 )) && r=0 || r=1; di $r "núcleo en marcha: $marcha de 7 servicios"
    (( nuestros == 7 || nuestros == 0 )) && r=0 || r=1
    di $r "núcleo: $( (( nuestros == 7 )) && echo "el nuestro" || { (( nuestros )) && echo "mezclado ($nuestros de 7 nuestros): $0 nucleo nuevo" || echo "el del 16-12"; })"
    [[ -f data/rf-plan.yaml ]] && scripts/rf-check.sh | sed 's/^/      /' || true
    echo "      ajustes: $([[ -f data/nextgen.conf ]] && sed -n '1,2p' data/nextgen.conf | grep -v '// campo' | head -1 || echo 'por defecto')"
    yo fpga || mal=1
    exit $mal
    ;;
  barrido)
    if OAI_IMAGE=$IMAGEN RF_PLAN=data/rf-plan.yaml scripts/campo/barrido.sh; then
      echo; echo "Si de verdad está libre, confirmarlo en el plan (hay que hacerlo antes de cada sesión; al acabar vuelve a «no»):"
      echo "  sed -i 's/^portadora_libre:.*/portadora_libre: sí/' $LAB/data/rf-plan.yaml"
    else falla "no está libre, o falló la captura: no emitir"; fi
    ;;
  emitir)
    hay "$IMAGEN" || falla "falta $IMAGEN: $0 instalar CARPETA"
    # Cada sesión deja la grabación de la subida en memoria, casi 1 GB, y nadie la borra
    libre=$(df --output=avail -BM /dev/shm | tail -1 | tr -dc 0-9)
    (( libre > 2000 )) || falla "quedan $libre MB en /dev/shm. Borrar las grabaciones que ya no hagan falta: $(ls -d /dev/shm/nb-campo.* 2>/dev/null | tr '\n' ' ')"
    # Con un Docker reciente, fix21.sh se para sin decir nada si el contenedor del eNB no existe todavía
    if ! docker inspect nb-enb-nbiot >/dev/null 2>&1; then
      ram=$(mktemp -d); mkdir "$ram"/{iq,tmp}
      CAMPO_FIX21=1 FIX21_RAM=$ram docker compose -f compose.yaml -f compose.usrp-red.yaml -f compose.fix21.yaml -f compose.cp2.yaml \
        --profile radio create --no-build enb-nbiot
      rm -r "$ram"
    fi
    antes=$(ultima); rc=0; scripts/campo/fix21.sh --emitir || rc=$?
    if [[ $(ultima) == "$antes" ]]; then falla "la sesión no llegó a empezar (código $rc): el motivo está más arriba"; fi
    yo informe; exit $rc
    ;;
  ping)
    echo "Esperando a que el eNB duerma al módem. Ctrl-C para acabar."
    desde=$(date +%s); hechos=0
    while sleep 0.5; do
      sueltas=$(docker logs --since "$desde" nb-enb-nbiot 2>&1 | grep -c 'conexion liberada (' || true)
      if (( sueltas <= hechos )); then hechos=$sueltas; continue; fi   # menos que antes: es otra sesión
      hechos=$sueltas
      ip=$(docker logs --since 24h nb-pgwc 2>&1 | sed -n 's/.*IPv4\[\(10\.58\.[0-9.]*\)\].*/\1/p' | tail -1)
      [[ -n $ip ]] || { echo "todavía sin dirección del módem"; continue; }
      sleep 2
      s=$(ultima)
      { echo "ping a $ip, $(date +%T)"; docker exec nb-pgwu ping -c 1 -W 12 "$ip" || true; } 2>&1 | tee -a "${s:-.}/ping.log"
    done
    ;;
  informe)
    s=${1:-$(ultima)}; [[ -n $s ]] || falla "no hay sesiones"
    python3 "$AQUI/informe.py" "$s" | tee "$s/nextgen.txt"
    ;;
  *) falla "orden desconocida: $orden. $0 --help" ;;
esac
