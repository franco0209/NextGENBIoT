# UHD 4.10 para el eNB: la misma versión que Lain5G (docs/radio.md). Tarda unos 8 minutos y no cambia, así que va aparte:
#   docker build -t nextgenbiot/uhd:4.10 docker/uhd
# La imagen resultante solo lleva /opt/uhd (15 MB): biblioteca, cabeceras y herramientas.
# UHD, la misma versión que Lain5G, desde su etiqueta: el repositorio de Ettus solo ofrece la última. Únicamente el X300
# (el equipo de campo) y el B200, más las herramientas para buscar el equipo y comprobar o cargar su FPGA.
FROM ubuntu:22.04@sha256:0e0a0fc6d18feda9db1590da249ac93e8d5abfea8f4c3c0c849ce512b5ef8982 AS uhd
ARG DEBIAN_FRONTEND=noninteractive
ARG JOBS=4
ARG UHD_VERSION=v4.10.0.0
ARG UHD_COMMIT=2af4ddb96219a99d2300804830e0971f79557b23
RUN apt-get update \
    && apt-get install -y --no-install-recommends build-essential cmake git ca-certificates python3 python3-mako pkg-config \
       libusb-1.0-0-dev libboost-chrono-dev libboost-date-time-dev libboost-filesystem-dev libboost-program-options-dev \
       libboost-serialization-dev libboost-system-dev libboost-thread-dev \
    && rm -rf /var/lib/apt/lists/*
RUN git clone -q --depth 1 --branch "${UHD_VERSION}" https://github.com/EttusResearch/uhd.git /tmp/uhd \
    && test "$(git -C /tmp/uhd rev-parse HEAD)" = "${UHD_COMMIT}" \
    && mkdir /tmp/uhd/host/build && cd /tmp/uhd/host/build \
    && (cmake -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/opt/uhd -DENABLE_X300=ON -DENABLE_B200=ON \
         -DENABLE_B100=OFF -DENABLE_USRP1=OFF -DENABLE_USRP2=OFF -DENABLE_MPMD=OFF -DENABLE_OCTOCLOCK=OFF -DENABLE_DPDK=OFF \
         -DENABLE_PYTHON_API=OFF -DENABLE_C_API=OFF -DENABLE_EXAMPLES=OFF -DENABLE_TESTS=OFF -DENABLE_SIM=OFF \
         -DENABLE_MANUAL=OFF -DENABLE_DOXYGEN=OFF -DENABLE_MAN_PAGES=OFF -DENABLE_UTILS=ON .. > /tmp/uhd.log 2>&1 \
         && make -j"${JOBS}" install >> /tmp/uhd.log 2>&1 || { tail -n 40 /tmp/uhd.log; exit 1; }) \
    && grep -A40 "UHD enabled components" /tmp/uhd.log | head -40 \
    && strip --strip-unneeded /opt/uhd/lib/libuhd.so.*.*.* /opt/uhd/bin/uhd_* 2>/dev/null; rm -rf /tmp/uhd; ls /opt/uhd/bin /opt/uhd/lib

FROM scratch
COPY --from=uhd /opt/uhd /opt/uhd
