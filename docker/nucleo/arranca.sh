#!/bin/bash
# Arranca el núcleo dentro de su contenedor (docker/nucleo). Deja en /captura un registro por programa y el archivo
# nucleo.listo cuando el MME ya atiende. Si cae cualquiera de los programas, termina con error.
#   NIVEL=debug: registros completos del MME
set -e
REG=/captura; mkdir -p $REG; rm -f $REG/nucleo.listo
ip link set lo up
ip tuntap add name ogstun mode tun
ip addr add 10.45.0.1/16 dev ogstun
ip link set ogstun up
mongod --dbpath /nucleo/db --bind_ip 127.0.0.1 --wiredTigerCacheSizeGB 0.25 --fork --logpath $REG/mongo.log > /dev/null
trap 'kill $(jobs -p) 2>/dev/null; wait' TERM INT
for n in hss pcrf sgwu sgwc upf smf mme; do
  rm -f $REG/$n.log
  nivel=info; [ $n != mme ] || nivel=${NIVEL:-info}
  /opt/open5gs/bin/open5gs-${n}d -c /nucleo/nucleo.yaml -l $REG/$n.log -e $nivel > /dev/null 2>&1 &
done
escrito() { grep -q "$2" $REG/$1.log 2>/dev/null; }
for i in $(seq 150); do
  if escrito mme 's1ap_server()' && escrito mme "CONNECTED TO 'hss" && escrito smf "CONNECTED TO 'pcrf" \
     && escrito sgwc 'PFCP associated' && escrito smf 'PFCP associated'; then
    : > $REG/nucleo.listo; break
  fi
  sleep 0.1
done
wait -n || true
echo "un programa del núcleo ha terminado" >&2
exit 1
