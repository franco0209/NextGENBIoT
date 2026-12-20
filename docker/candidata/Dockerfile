# Versión candidata de nextGeNBIot compilada ENCIMA de la referencia (E1), con la misma cadena (Ubuntu 16.04).
# Solo se copian los archivos de enb/ cuyo contenido difiere; cp les pone la hora actual y make recompila
# exactamente esos (y lo que dependa de ellos). Sirve para E4 y cualquier cambio de código que no toque
# la construcción; E2 y E3 tienen su propia imagen.
ARG BASE=nextgenbiot/referencia:8bb4c94
FROM ${BASE}
ARG JOBS=4
COPY enb /opt/oai-nuevo
COPY tools/radio-falsa /opt/radio-falsa
RUN cd /opt/oai-nuevo \
    && find . -type f | sort | while read -r f; do \
         if ! cmp -s "$f" "/opt/oai/$f"; then mkdir -p "$(dirname "/opt/oai/$f")"; cp "$f" "/opt/oai/$f"; echo "cambia: $f"; fi; \
       done > /tmp/cambios.txt \
    && cat /tmp/cambios.txt \
    && rm -rf /opt/oai-nuevo
WORKDIR /opt/oai
RUN . ./oaienv && cd cmake_targets/lte_build_oai/build \
    && (make -j"${JOBS}" lte-softmodem oai_usrpdevif narrowcast_sib1 > /tmp/make.log 2>&1 || { tail -n 80 /tmp/make.log; exit 1; }) \
    && grep -cE "Building C(XX)? object" /tmp/make.log | sed 's/^/objetos recompilados: /' \
    && ./narrowcast_sib1 && python3 /opt/oai/tests/narrowcast/run.py \
    && if [ -f /opt/oai/tests/narrowcast/ajustes.py ]; then python3 /opt/oai/tests/narrowcast/ajustes.py; fi \
    && gcc -std=gnu99 -shared -fPIC -O2 -Wall -o /opt/radio-falsa/liboai_captura.so /opt/radio-falsa/captura.c \
         -I/opt/oai/targets/ARCH/COMMON
