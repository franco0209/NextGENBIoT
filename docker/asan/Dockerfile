# eNB completo con AddressSanitizer, para pasarle el UE simulado (docs/ue-simulado.md). No es para el campo.
#   docker build -f docker/asan/Dockerfile --build-arg BASE=nextgenbiot/compilacion:22.04 -t nextgenbiot/asan docker/asan
#   RITMO_US=4000 tools/ue-simulado.sh nextgenbiot/asan /tmp/ue-asan
# Cualquier fallo de memoria deja un informe en SALIDA/asan.PID. No se buscan fugas: OAI reserva a propósito sin liberar.
ARG BASE=nextgenbiot/compilacion:22.04
FROM ${BASE}
ARG JOBS=4
RUN cd /opt/oai \
    && sed -i '/^project(/a add_compile_options(-fsanitize=address -fno-omit-frame-pointer -g)\nadd_link_options(-fsanitize=address)' CMakeLists.txt \
    && cd cmake_targets/lte_build_oai/build \
    && (cmake . > /tmp/cmake.log 2>&1 || { tail -n 30 /tmp/cmake.log; exit 1; }) \
    && make clean > /dev/null \
    && (make -j"${JOBS}" lte-softmodem > /tmp/make.log 2>&1 || { grep -m30 -B2 -A6 "error" /tmp/make.log; tail -n 30 /tmp/make.log; exit 1; }) \
    && nm lte-softmodem | grep -q __asan_report
# Con ASan, dlopen deja de mirar junto al ejecutable: sin LD_LIBRARY_PATH no encuentra el módulo de radio simulada.
ENV LD_LIBRARY_PATH=/opt/oai/cmake_targets/lte_build_oai/build \
    ASAN_OPTIONS=detect_leaks=0:abort_on_error=1:halt_on_error=1:log_path=/captura/asan:print_stacktrace=1
