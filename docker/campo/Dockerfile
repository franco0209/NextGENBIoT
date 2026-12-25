# La imagen que va al laboratorio: el eNB de nextgenbiot/enb:22.04 con lo que esperan los scripts de campo de Narrowcast-NB
# (scripts/campo/), que se escribieron para la imagen de OAI. Con ella basta FIX21_IMAGE; ese repositorio no se toca.
#   docker build -t nextgenbiot/campo:22.04 docker/campo
# Pasos de la sesión: docs/sesion-campo.md
FROM nextgenbiot/uhd:4.10 AS uhd

# barrido.sh mide el espectro con el ejemplo rx_samples_to_file de UHD, que el eNB no necesita y no lleva. Misma versión que docker/uhd
FROM ubuntu:22.04@sha256:0e0a0fc6d18feda9db1590da249ac93e8d5abfea8f4c3c0c849ce512b5ef8982 AS barrido
ARG DEBIAN_FRONTEND=noninteractive
ARG UHD_COMMIT=2af4ddb96219a99d2300804830e0971f79557b23
RUN apt-get update && apt-get install -y --no-install-recommends g++ ca-certificates curl libusb-1.0-0 libboost-chrono-dev \
       libboost-filesystem-dev libboost-program-options-dev libboost-serialization-dev libboost-thread-dev \
    && rm -rf /var/lib/apt/lists/*
COPY --from=uhd /opt/uhd /usr/local
RUN ldconfig && curl -fsSLo /tmp/rx.cpp "https://raw.githubusercontent.com/EttusResearch/uhd/${UHD_COMMIT}/host/examples/rx_samples_to_file.cpp" \
    && echo "ddc0fe458292020b633e768748f150ef4eab24e80524c89f6ddb638860ee6681  /tmp/rx.cpp" | sha256sum -c - \
    && g++ -std=c++17 -O2 /tmp/rx.cpp -o /rx_samples_to_file -luhd -lboost_program_options -lboost_filesystem -lboost_thread -lboost_chrono -lpthread \
    && strip /rx_samples_to_file

FROM nextgenbiot/enb:22.04
ARG REVISION=sin-anotar
LABEL org.opencontainers.image.revision="${REVISION}"
COPY --from=barrido /rx_samples_to_file /usr/lib/uhd/examples/rx_samples_to_file
COPY lte-softmodem /opt/oai/cmake_targets/lte_build_oai/build/lte-softmodem
RUN chmod 755 /opt/oai/cmake_targets/lte_build_oai/build/lte-softmodem \
    && ! ldd /usr/lib/uhd/examples/rx_samples_to_file | grep "not found"
ENTRYPOINT []
CMD ["/scripts/oai-enb-start.sh"]
