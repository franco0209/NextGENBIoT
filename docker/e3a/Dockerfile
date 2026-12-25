# E3 de nextGeNBIot: el eNB en Ubuntu 22.04, la misma base que Lain5G. Dos etapas, más UHD 4.10 de docker/uhd:
#   compilacion: asn1c fijado + dependencias de desarrollo + lte-softmodem, controlador del USRP y pruebas (también
#                sirve al oráculo, que pone la radio falsa en el lugar del controlador);
#   ejecucion:   solo los binarios y las bibliotecas que necesitan (la imagen liviana).
# UHD 4.10 ya compilada (docker/uhd; se construye una sola vez: tools/candidata.sh lo hace si falta).
FROM nextgenbiot/uhd:4.10 AS uhd

FROM ubuntu:22.04@sha256:0e0a0fc6d18feda9db1590da249ac93e8d5abfea8f4c3c0c849ce512b5ef8982 AS compilacion
ARG DEBIAN_FRONTEND=noninteractive
ARG JOBS=4
# asn1c de Eurecom: el mismo commit que usó la referencia (docs/manifiesto-referencia.md).
ARG ASN1C_COMMIT=224dc1f991b7e7ad705ce92e171b942f87b7b7e7
RUN apt-get update \
    && apt-get install -y --no-install-recommends \
       build-essential cmake git ca-certificates python3 autoconf automake libtool bison flex castxml \
       libconfig-dev libssl-dev nettle-dev libsctp-dev libxml2-dev \
    && rm -rf /var/lib/apt/lists/*
RUN git clone https://gitlab.eurecom.fr/oai/asn1c.git /tmp/asn1c \
    && git -C /tmp/asn1c checkout -q "${ASN1C_COMMIT}" \
    && cd /tmp/asn1c && (./configure > /tmp/asn1c.log 2>&1 && make -j"${JOBS}" >> /tmp/asn1c.log 2>&1 \
         || { tail -n 40 /tmp/asn1c.log; exit 1; }) \
    && make install > /dev/null && cd / && rm -rf /tmp/asn1c
RUN apt-get update && apt-get install -y --no-install-recommends ccache && rm -rf /var/lib/apt/lists/*
RUN apt-get update && apt-get install -y --no-install-recommends libboost-dev libboost-thread-dev libboost-filesystem-dev \
       libboost-serialization-dev libboost-chrono-dev libusb-1.0-0 && rm -rf /var/lib/apt/lists/*
COPY --from=uhd /opt/uhd /usr/local
RUN ldconfig
COPY enb /opt/oai
COPY nb /opt/nb
COPY config/enb.fix21.conf.tmpl /opt/config/
WORKDIR /opt/oai/cmake_targets/lte_build_oai/build
# gcc 11 usa -fno-common por defecto; el código de OAI define variables globales en cabeceras.
# Una función sin declarar o un entero usado como puntero son errores: con punteros de 64 bits recortan la dirección
# (docs/correcciones.md, O10). gcc solo avisa, y el aviso se perdía entre cientos.
# ccache (en una caché de BuildKit, fuera de la imagen) evita recompilar el ASN.1 generado, que casi nunca cambia.
RUN --mount=type=cache,target=/ccache,id=nextgenbiot-ccache \
    export CCACHE_DIR=/ccache CCACHE_MAXSIZE=600M \
    && (cmake -DCMAKE_BUILD_TYPE=RelWithDebInfo -DNB_C_EXTRA="-fcommon -Werror=implicit-function-declaration -Werror=int-conversion" -DNB_CXX_STD=c++17 -DCMAKE_C_COMPILER_LAUNCHER=ccache /opt/oai \
         > /tmp/cmake.log 2>&1 || { tail -n 60 /tmp/cmake.log; exit 1; }) \
    && (make -j"${JOBS}" lte-softmodem oai_usrpdevif narrowcast_sib1 > /tmp/make.log 2>&1 || { grep -m30 -E "error" /tmp/make.log; tail -n 40 /tmp/make.log; exit 1; }) \
    && grep -c "warning:" /tmp/make.log | sed 's/^/avisos del compilador: /' \
    && ./narrowcast_sib1 && python3 /opt/oai/tests/narrowcast/run.py \
    && python3 /opt/oai/tests/narrowcast/exactitud.py \
    && python3 /opt/oai/tests/narrowcast/memoria.py \
    && python3 /opt/oai/tests/narrowcast/bajada.py \
    && g++ -std=c++17 -O2 -Wall -Werror /opt/oai/tests/narrowcast/x300_start.cpp -luhd -o /tmp/x300_start && /tmp/x300_start \
    && g++ -std=c++20 -O3 -march=haswell -ffast-math -Wall -Wextra -Werror /opt/nb/pruebas/subida.cpp /opt/nb/phy/ul/nb_ul.cpp -o /tmp/subida && /tmp/subida \
    && g++ -std=c++20 -O3 -march=haswell -ffast-math -Wall -Wextra -Werror /opt/nb/pruebas/concesion.cpp /opt/nb/phy/ul/nb_ul.cpp -o /tmp/concesion && /tmp/concesion \
    && g++ -std=c++20 -O2 -mavx2 -ffp-contract=off -g -fsanitize=address,undefined -Wall -Wextra -Werror -I/opt/nb/radio -I/opt/nb/mac -I/opt/nb/phy/dl -I/opt/nb/phy/ul /opt/nb/pruebas/radio.cpp \
         /opt/nb/radio/nb_radio.cpp /opt/nb/phy/dl/nb_dl.cpp /opt/nb/phy/ul/nb_ul.cpp -o /tmp/radio && /tmp/radio \
    && g++ -std=c++20 -O1 -g -fsanitize=address,undefined -Wall -Wextra -Wno-missing-field-initializers -Werror /opt/nb/pruebas/mac.cpp -o /tmp/mac && /tmp/mac \
    && g++ -std=c++20 -O2 -march=haswell -g -fsanitize=address,undefined -Wall -Wextra -Werror /opt/nb/pruebas/nas.cpp -o /tmp/nas && /tmp/nas \
    && g++ -std=c++20 -O1 -g -fsanitize=address,undefined -Wall -Wextra -Werror /opt/nb/pruebas/rrc.cpp /opt/nb/rrc/nb_rrc.cpp -o /tmp/rrc \
    && ASAN_OPTIONS=detect_leaks=0 /tmp/rrc \
    && g++ -std=c++20 -O1 -g -fsanitize=address,undefined -Wall -Wextra -Werror /opt/nb/pruebas/s1ap.cpp /opt/nb/s1ap/nb_s1ap.cpp -o /tmp/s1ap && /tmp/s1ap \
    && gcc -Wall -Wextra -Werror -c /opt/oai/common/utils/nb_ajustes.c -o /tmp/ajustes.o \
    && g++ -std=c++20 -O1 -g -fsanitize=address,undefined -Wall -Wextra -Werror -I/opt/oai/common/utils /opt/nb/pruebas/config.cpp /opt/nb/config/nb_config.cpp /tmp/ajustes.o -lconfig -o /tmp/config \
    && ASAN_OPTIONS=detect_leaks=0 /tmp/config /opt/config/enb.fix21.conf.tmpl
# Para la imagen final, sin la información de depuración (más de la mitad del binario); queda en lte-softmodem.debug.
RUN mkdir -p /opt/nextgenbiot \
    && objcopy --only-keep-debug lte-softmodem /opt/nextgenbiot/lte-softmodem.debug \
    && strip --strip-debug -o /opt/nextgenbiot/lte-softmodem lte-softmodem \
    && objcopy --add-gnu-debuglink=/opt/nextgenbiot/lte-softmodem.debug /opt/nextgenbiot/lte-softmodem \
    && strip --strip-unneeded -o /opt/nextgenbiot/liboai_device.so liboai_usrpdevif.so

FROM ubuntu:22.04@sha256:0e0a0fc6d18feda9db1590da249ac93e8d5abfea8f4c3c0c849ce512b5ef8982 AS ejecucion
ARG DEBIAN_FRONTEND=noninteractive
RUN apt-get update \
    && apt-get install -y --no-install-recommends libconfig9 libssl3 libnettle8 libsctp1 libxml2 \
       libusb-1.0-0 libboost-chrono1.74.0 libboost-filesystem1.74.0 libboost-serialization1.74.0 libboost-thread1.74.0 \
       libboost-program-options1.74.0 \
    && rm -rf /var/lib/apt/lists/*
# lte-softmodem carga el controlador del USRP (liboai_device.so) con dlopen desde su misma carpeta.
COPY --from=compilacion /opt/nextgenbiot/lte-softmodem /opt/nextgenbiot/liboai_device.so /opt/nextgenbiot/
COPY --from=uhd /opt/uhd/lib/ /usr/local/lib/
COPY --from=uhd /opt/uhd/bin/uhd_find_devices /opt/uhd/bin/uhd_usrp_probe /opt/uhd/bin/uhd_image_loader /usr/local/bin/
RUN rm -rf /usr/local/lib/cmake /usr/local/lib/pkgconfig /usr/local/lib/*.a && ldconfig \
    && ! ldd /opt/nextgenbiot/lte-softmodem /opt/nextgenbiot/liboai_device.so /usr/local/bin/uhd_* | grep "not found"
WORKDIR /opt/nextgenbiot
ENTRYPOINT ["/opt/nextgenbiot/lte-softmodem"]
