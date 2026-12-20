# E1 de nextGeNBIot: construcción de REFERENCIA de enb/ (OAI 8bb4c94 sin cambios de código).
# Usa la misma cadena que la imagen de campo de Narrowcast-NB (Ubuntu 16.04, build_oai -I --eNB -x -w USRP)
# y además exporta compile_commands.json y las dependencias de cabeceras, para la poda de E2.
# Imagen grande (~5-6 GB): es la vara de medir, no la imagen final.
FROM ubuntu:16.04

ARG DEBIAN_FRONTEND=noninteractive
ARG JOBS=4

RUN apt-get update \
    && apt-get install -y --no-install-recommends sudo git ca-certificates lsb-release iproute2 iputils-ping python3 \
    && rm -rf /var/lib/apt/lists/*

COPY enb /opt/oai
COPY tools/radio-falsa /opt/radio-falsa
WORKDIR /opt/oai

# Paso 1, igual que la imagen de campo: dependencias del sistema (incluye UHD 3.15) y primera compilación.
RUN . ./oaienv && cd cmake_targets \
    && (./build_oai -I --eNB -x -w USRP --install-system-files > /tmp/build_oai.log 2>&1 || { tail -n 80 /tmp/build_oai.log; exit 1; }) \
    && test -x lte_build_oai/build/lte-softmodem \
    && rm -rf /var/lib/apt/lists/*

# Paso 2: los mismos objetivos que la imagen de campo, con la lista de compilación exportada.
RUN . ./oaienv && cd cmake_targets/lte_build_oai/build \
    && cmake -DCMAKE_EXPORT_COMPILE_COMMANDS=ON .. > /tmp/cmake.log 2>&1 \
    && (make -j"${JOBS}" lte-softmodem oai_usrpdevif narrowcast_sib1 > /tmp/make.log 2>&1 || { tail -n 60 /tmp/make.log; exit 1; }) \
    && ln -sf liboai_usrpdevif.so liboai_device.so \
    && test -s compile_commands.json

# Paso 3: pruebas sin radio del fork y la radio falsa de captura (oráculo DL).
RUN cd cmake_targets/lte_build_oai/build && ./narrowcast_sib1 && python3 /opt/oai/tests/narrowcast/run.py \
    && gcc -std=gnu99 -shared -fPIC -O2 -Wall -o /opt/radio-falsa/liboai_captura.so /opt/radio-falsa/captura.c \
         -I/opt/oai/targets/ARCH/COMMON

LABEL org.opencontainers.image.revision="8bb4c9461169e242f7a458b2ddf69d65eb4a1c74" \
      org.opencontainers.image.title="nextGeNBIot referencia E1"
