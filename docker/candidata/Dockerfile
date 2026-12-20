# Iteración rápida: compila los archivos de enb/ que difieren de una imagen de compilación ya hecha (docker/e3a,
# etapa «compilacion») y lo que dependa de ellos. Tarda segundos en vez de minutos y solo ocupa lo recompilado.
#   docker build -f docker/candidata/Dockerfile --build-arg BASE=nextgenbiot/compilacion:22.04 -t nextgenbiot/candidata:NOMBRE .
# No vale para cambios en la construcción (CMakeLists.txt) ni sustituye a la comprobación final: lo que se da por
# bueno se compila desde cero con docker/e3a.
ARG BASE=nextgenbiot/compilacion:22.04
FROM ${BASE}
ARG JOBS=4
COPY enb /opt/oai-nuevo
COPY nb /opt/nb
WORKDIR /opt/oai/cmake_targets/lte_build_oai/build
RUN cd /opt/oai-nuevo \
    && find . -type f ! -name CMakeLists.txt | sort | while read -r f; do \
         if ! cmp -s "$f" "/opt/oai/$f"; then mkdir -p "$(dirname "/opt/oai/$f")"; cp "$f" "/opt/oai/$f"; echo "cambia: $f"; fi; \
       done \
    && cd /opt/oai && find . -type f ! -path './cmake_targets/lte_build_oai/*' ! -name CMakeLists.txt | while read -r f; do \
         [ -e "/opt/oai-nuevo/$f" ] || { rm -f "$f"; echo "se quita: $f"; }; \
       done \
    && rm -rf /opt/oai-nuevo && cd cmake_targets/lte_build_oai/build \
    && (make -j"${JOBS}" lte-softmodem oai_usrpdevif narrowcast_sib1 > /tmp/make.log 2>&1 || { grep -m30 -B2 -A6 "error" /tmp/make.log; tail -n 20 /tmp/make.log; exit 1; }) \
    && grep -cE "Building C(XX)? object" /tmp/make.log | sed 's/^/objetos recompilados: /' \
    && { grep -E "warning:" /tmp/make.log | grep -E "implicit-function|int-conversion|incompatible-pointer|uninitialized|array-bounds" | sort -u || true; } \
    && ./narrowcast_sib1 && for p in run ajustes exactitud bajada; do \
         if [ -f /opt/oai/tests/narrowcast/$p.py ]; then python3 /opt/oai/tests/narrowcast/$p.py; fi; done
