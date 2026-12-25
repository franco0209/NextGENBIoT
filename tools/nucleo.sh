#!/usr/bin/env bash
# La red de detrás del eNB para probarlo sin laboratorio: el fork NB-IoT de Open5GS entero (MME, HSS, SGW, SMF, PCRF y UPF) y 64
# abonados de prueba, en la imagen nextgenbiot/nucleo (docker/nucleo). La usa tools/ue-avisos.py. No es para el campo.
#   tools/nucleo.sh [COMMIT]           con esa versión del fork, o la de abajo. Unos 3 minutos; necesita red
#   FORK=DIRECTORIO tools/nucleo.sh    con un árbol del fork que ya esté en el disco, tal como esté
set -euo pipefail
cd "$(dirname "$0")/.."
REPO=https://github.com/franco0209/open5gs-nbiot
COMMIT=${1:-367e6856463b179c6602fc281591ad64aa9f7c51}   # rama cp-ciot-datos, 25-12-2026
if [[ -z ${FORK:-} ]]; then
  FORK=$(mktemp -d); trap 'rm -rf "$FORK"' EXIT
  git -C "$FORK" init -q
  git -C "$FORK" fetch -q --depth 1 "$REPO" "$COMMIT"
  git -C "$FORK" checkout -q FETCH_HEAD
fi
docker build -f docker/nucleo/Dockerfile --build-context "fork=$FORK" -t "${IMAGEN:-nextgenbiot/nucleo}" docker/nucleo
