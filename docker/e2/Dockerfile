# E2 de nextGeNBIot: el eNB con la construcción nueva (enb/CMakeLists.txt), compilado desde cero con la misma
# cadena de la referencia (Ubuntu 16.04, gcc 5.4, UHD 3.15). Mismas rutas que la referencia (/opt/oai y
# cmake_targets/lte_build_oai/build), para poder comparar los objetos uno a uno con tools/e2_comparar_objetos.py.
ARG BASE=nextgenbiot/referencia:8bb4c94
FROM ${BASE}
ARG JOBS=4
RUN rm -rf /opt/oai
COPY enb /opt/oai
COPY tools/radio-falsa /opt/radio-falsa
WORKDIR /opt/oai/cmake_targets/lte_build_oai/build
RUN (cmake -DCMAKE_BUILD_TYPE=RelWithDebInfo /opt/oai > /tmp/cmake.log 2>&1 || { tail -n 60 /tmp/cmake.log; exit 1; }) \
    && (make -j"${JOBS}" lte-softmodem oai_usrpdevif narrowcast_sib1 > /tmp/make.log 2>&1 || { tail -n 80 /tmp/make.log; exit 1; }) \
    && ln -sf liboai_usrpdevif.so liboai_device.so \
    && ./narrowcast_sib1 && python3 /opt/oai/tests/narrowcast/run.py && python3 /opt/oai/tests/narrowcast/ajustes.py \
    && python3 /opt/oai/tests/narrowcast/exactitud.py \
    && gcc -std=gnu99 -shared -fPIC -O2 -Wall -o /opt/radio-falsa/liboai_captura.so /opt/radio-falsa/captura.c \
         -I/opt/oai/targets/ARCH/COMMON
