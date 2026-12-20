# E3a de nextGeNBIot: el eNB en Ubuntu 22.04 (la misma base que Lain5G), sin UHD.
# La radio falsa de captura ocupa el lugar del controlador del USRP, así que se puede comparar con la referencia
# sin hardware (oráculo DL). El controlador del USRP es E3b. Dos etapas:
#   compilacion: asn1c fijado + dependencias de desarrollo + lte-softmodem y pruebas (también sirve al oráculo);
#   ejecucion:   solo el binario y las bibliotecas que necesita (la imagen liviana).
FROM ubuntu:22.04@sha256:0e0a0fc6d18feda9db1590da249ac93e8d5abfea8f4c3c0c849ce512b5ef8982 AS compilacion
ARG DEBIAN_FRONTEND=noninteractive
ARG JOBS=4
# asn1c de Eurecom: el mismo commit que usó la referencia (docs/manifiesto-referencia.md).
ARG ASN1C_COMMIT=224dc1f991b7e7ad705ce92e171b942f87b7b7e7
RUN apt-get update \
    && apt-get install -y --no-install-recommends \
       build-essential cmake git ca-certificates python3 autoconf automake libtool bison flex castxml \
       libconfig-dev libssl-dev nettle-dev libsctp-dev libxml2-dev libforms-dev \
    && rm -rf /var/lib/apt/lists/*
RUN git clone https://gitlab.eurecom.fr/oai/asn1c.git /tmp/asn1c \
    && git -C /tmp/asn1c checkout -q "${ASN1C_COMMIT}" \
    && cd /tmp/asn1c && (./configure > /tmp/asn1c.log 2>&1 && make -j"${JOBS}" >> /tmp/asn1c.log 2>&1 \
         || { tail -n 40 /tmp/asn1c.log; exit 1; }) \
    && make install > /dev/null && cd / && rm -rf /tmp/asn1c
COPY enb /opt/oai
COPY tools/radio-falsa /opt/radio-falsa
WORKDIR /opt/oai/cmake_targets/lte_build_oai/build
# gcc 11 usa -fno-common por defecto; el código de OAI define variables globales en cabeceras.
RUN (cmake -DCMAKE_BUILD_TYPE=RelWithDebInfo -DNB_C_EXTRA=-fcommon /opt/oai > /tmp/cmake.log 2>&1 \
         || { tail -n 60 /tmp/cmake.log; exit 1; }) \
    && (make -j"${JOBS}" lte-softmodem narrowcast_sib1 > /tmp/make.log 2>&1 || { grep -m30 -E "error" /tmp/make.log; tail -n 40 /tmp/make.log; exit 1; }) \
    && grep -c "warning:" /tmp/make.log | sed 's/^/avisos del compilador: /' \
    && ./narrowcast_sib1 && python3 /opt/oai/tests/narrowcast/run.py && python3 /opt/oai/tests/narrowcast/ajustes.py \
    && gcc -std=gnu99 -shared -fPIC -O2 -Wall -o /opt/radio-falsa/liboai_captura.so /opt/radio-falsa/captura.c \
         -I/opt/oai/targets/ARCH/COMMON

FROM ubuntu:22.04@sha256:0e0a0fc6d18feda9db1590da249ac93e8d5abfea8f4c3c0c849ce512b5ef8982 AS ejecucion
ARG DEBIAN_FRONTEND=noninteractive
RUN apt-get update \
    && apt-get install -y --no-install-recommends libconfig9 libssl3 libnettle8 libsctp1 libxml2 libforms2 \
    && rm -rf /var/lib/apt/lists/*
COPY --from=compilacion /opt/oai/cmake_targets/lte_build_oai/build/lte-softmodem /opt/nextgenbiot/lte-softmodem
RUN ldd /opt/nextgenbiot/lte-softmodem | grep "not found" && exit 1 || true
WORKDIR /opt/nextgenbiot
ENTRYPOINT ["/opt/nextgenbiot/lte-softmodem"]
