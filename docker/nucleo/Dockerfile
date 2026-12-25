# El núcleo de la red para probar el eNB sin laboratorio: el fork NB-IoT de Open5GS (MME, HSS, SGW, SMF, PCRF y UPF), con
# su MongoDB y los abonados de prueba ya dados de alta. No es para el campo. Lo construye tools/nucleo.sh:
#   docker build -f docker/nucleo/Dockerfile --build-context fork=ARBOL_DEL_FORK -t nextgenbiot/nucleo docker/nucleo
FROM ubuntu:22.04 AS compilacion
RUN apt-get update && DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends \
      build-essential flex bison git cmake meson ninja-build pkg-config ca-certificates libsctp-dev libgnutls28-dev \
      libgcrypt-dev libssl-dev libidn11-dev libmongoc-dev libbson-dev libyaml-dev libmicrohttpd-dev \
      libcurl4-gnutls-dev libnghttp2-dev libtins-dev libtalloc-dev \
    && rm -rf /var/lib/apt/lists/*
WORKDIR /o
COPY --from=fork . /o
# meson baja freeDiameter y las demás dependencias que el fork no lleva dentro
RUN set -e; \
    meson setup /obra /o --prefix=/opt/open5gs -Dbuildtype=debugoptimized > /tmp/meson.log 2>&1 \
      || { tail -n 40 /tmp/meson.log; exit 1; }; \
    ninja -C /obra $(for n in mme hss sgwc sgwu smf upf pcrf; do echo src/$n/open5gs-${n}d; done) \
      $(ninja -C /obra -t targets all | sed -n 's/^\(.*\.fdx\): .*/\1/p') > /tmp/ninja.log 2>&1 \
      || { grep -m20 -B2 -A8 'error' /tmp/ninja.log; tail -n 20 /tmp/ninja.log; exit 1; }; \
    mkdir -p /opt/open5gs/bin /opt/open5gs/lib; \
    for n in mme hss sgwc sgwu smf upf pcrf; do cp /obra/src/$n/open5gs-${n}d /opt/open5gs/bin/; done; \
    find /obra /o/subprojects -name '*.fdx' -type f -exec cp {} /opt/open5gs/lib/ \; ; \
    find /obra -name 'lib*.so*' ! -name '*.p' ! -type d -exec cp -a {} /opt/open5gs/lib/ \;

# mongod y la base de datos con los abonados dentro: así el núcleo arranca en un segundo
FROM mongo:6.0 AS datos
COPY abonados.js /
RUN mkdir -p /nucleo/db && mongod --dbpath /nucleo/db --bind_ip 127.0.0.1 --fork --logpath /tmp/mongo.log > /dev/null \
    && mongosh --quiet open5gs /abonados.js && mongod --dbpath /nucleo/db --shutdown > /dev/null

FROM ubuntu:22.04 AS nucleo
RUN apt-get update && DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends \
      libsctp1 libgnutls30 libgcrypt20 libssl3 libidn12 libmongoc-1.0-0 libbson-1.0-0 libyaml-0-2 libmicrohttpd12 \
      libcurl3-gnutls libcurl4 libnghttp2-14 libtins4.0 libtalloc2 iproute2 iputils-ping python3-minimal \
    && rm -rf /var/lib/apt/lists/*
COPY --from=datos /usr/bin/mongod /usr/bin/
COPY --from=datos /nucleo/db /nucleo/db
COPY --from=compilacion /opt/open5gs /opt/open5gs
COPY nucleo.yaml arranca.sh /nucleo/
ENV LD_LIBRARY_PATH=/opt/open5gs/lib
RUN chmod +x /nucleo/arranca.sh && ! ldd /usr/bin/mongod /opt/open5gs/bin/* /opt/open5gs/lib/*.fdx | grep "not found"
ENTRYPOINT ["/nucleo/arranca.sh"]
