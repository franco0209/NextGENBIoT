# Iteración rápida: compila los archivos de enb/ que difieren de una imagen de compilación ya hecha (docker/e3a,
# etapa «compilacion», u otra candidata) y lo que dependa de ellos. Tarda segundos si no cambia la construcción.
#   docker build -f docker/candidata/Dockerfile --build-arg BASE=nextgenbiot/compilacion:22.04 -t nextgenbiot/candidata:NOMBRE .
# También copia los CMakeLists.txt: si cambian, make vuelve a configurar y recompila todo (minutos y ~2 GB de capa).
# El código generado (ASN.1) solo se rehace al configurar: si cambia su origen, se configura a mano.
# Deja en /opt/nextgenbiot el binario sin símbolos, para docker/candidata/Dockerfile.ejecucion. No sustituye a la
# comprobación final: lo que se da por bueno se compila desde cero con docker/e3a.
ARG BASE=nextgenbiot/compilacion:22.04
FROM ${BASE}
ARG JOBS=4
COPY enb /opt/oai-nuevo
COPY nb /opt/nb
COPY config/enb.fix21.conf.tmpl /opt/config/
WORKDIR /opt/oai/cmake_targets/lte_build_oai/build
RUN rm -f /tmp/reconfigurar && cd /opt/oai-nuevo \
    && find . -type f | sort | while read -r f; do \
         if ! cmp -s "$f" "/opt/oai/$f"; then mkdir -p "$(dirname "/opt/oai/$f")"; cp "$f" "/opt/oai/$f"; echo "cambia: $f"; \
           case "$f" in *fix_asn1*|*.asn) : > /tmp/reconfigurar ;; esac; fi; \
       done \
    && cd /opt/oai && find . -type f ! -path './cmake_targets/lte_build_oai/*' | while read -r f; do \
         [ -e "/opt/oai-nuevo/$f" ] || { rm -f "$f"; echo "se quita: $f"; }; \
       done \
    && rm -rf /opt/oai-nuevo && cd cmake_targets/lte_build_oai/build \
    && { [ ! -e /tmp/reconfigurar ] || cmake . > /tmp/cmake.log 2>&1 || { tail -n 30 /tmp/cmake.log; exit 1; }; } \
    && (make -j"${JOBS}" lte-softmodem oai_usrpdevif narrowcast_sib1 > /tmp/make.log 2>&1 || { grep -m30 -B2 -A6 "error" /tmp/make.log; tail -n 30 /tmp/make.log; exit 1; }) \
    && grep -cE "Building C(XX)? object" /tmp/make.log | sed 's/^/objetos recompilados: /' \
    && { grep -E "warning:" /tmp/make.log | grep -E "implicit-function|int-conversion|incompatible-pointer|uninitialized|array-bounds" | sort -u || true; } \
    && ./narrowcast_sib1 && for p in run exactitud memoria bajada planificador; do \
         if [ -f /opt/oai/tests/narrowcast/$p.py ]; then python3 /opt/oai/tests/narrowcast/$p.py; fi; done \
    && g++ -std=c++20 -O2 -mavx2 -ffp-contract=off -I/opt/nb/radio -I/opt/nb/mac -I/opt/nb/phy/dl -I/opt/nb/phy/ul /opt/nb/pruebas/radio.cpp \
         /opt/nb/radio/nb_radio.cpp /opt/nb/phy/dl/nb_dl.cpp /opt/nb/phy/ul/nb_ul.cpp -o /tmp/radio && /tmp/radio \
    && gcc -c /opt/oai/common/utils/nb_ajustes.c -o /tmp/ajustes.o \
    && g++ -std=c++20 -O1 -I/opt/oai/common/utils /opt/nb/pruebas/config.cpp /opt/nb/config/nb_config.cpp /tmp/ajustes.o -lconfig -o /tmp/config \
    && /tmp/config /opt/config/enb.fix21.conf.tmpl \
    && mkdir -p /opt/nextgenbiot \
    && objcopy --only-keep-debug lte-softmodem /opt/nextgenbiot/lte-softmodem.debug \
    && strip --strip-debug -o /opt/nextgenbiot/lte-softmodem lte-softmodem \
    && objcopy --add-gnu-debuglink=/opt/nextgenbiot/lte-softmodem.debug /opt/nextgenbiot/lte-softmodem \
    && strip --strip-unneeded -o /opt/nextgenbiot/liboai_device.so liboai_usrpdevif.so
