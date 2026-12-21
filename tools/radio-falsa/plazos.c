/* Control Linux sin eNB, UHD ni radio. Una activación por subtrama.
 * Se mide el despertar antes de hacer trabajo. Sin E/S durante la prueba. */
#define _POSIX_C_SOURCE 200809L
#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static int64_t ahora(void)
{
    struct timespec t;
    if (clock_gettime(CLOCK_MONOTONIC, &t)) {
        perror("clock_gettime");
        exit(2);
    }
    return (int64_t)t.tv_sec * 1000000000 + t.tv_nsec;
}

int main(int argc, char **argv)
{
    char *fin = NULL;
    long segundos = argc == 2 ? strtol(argv[1], &fin, 10) : 0;
    if (segundos < 1 || segundos > 3600 || *fin) {
        fprintf(stderr, "Uso: %s SEGUNDOS (1 a 3600)\n", argv[0]);
        return 2;
    }
    /* 4 subtramas de adelanto menos una para recibir el bloque y
     * tx_sample_advance de 50 muestras a 7,68 MS/s. */
    const int64_t margen = (3 * 7680 - 50) * 1000000000LL / 7680000;
    const int64_t inicio = ahora();
    long tardios = 0, rachas = 0, peor = 0;
    int anterior = 0;
    int64_t maximo = 0;
    for (long i = 1; i <= segundos * 1000; ++i) {
        const int64_t objetivo = inicio + i * 1000000LL;
        struct timespec t = {objetivo / 1000000000, objetivo % 1000000000};
        int error;
        do {
            error = clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &t, NULL);
        } while (error == EINTR);
        if (error) {
            fprintf(stderr, "clock_nanosleep: %s\n", strerror(error));
            return 2;
        }
        const int64_t demora = ahora() - objetivo;
        if (demora > maximo) {
            maximo = demora;
            peor = i;
        }
        int tarde = demora > margen;
        tardios += tarde;
        rachas += tarde && !anterior;
        anterior = tarde;
    }
    printf("plazos=%ld tardios=%ld rachas=%ld max_us=%.3f instante_ms=%ld\n",
           segundos * 1000, tardios, rachas, maximo / 1000.0, peor);
    return tardios != 0;
}
