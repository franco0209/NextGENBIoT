/* nextGeNBIot (2026): la información de sistema que emite la celda. Una sola. */
#ifndef SI_NB_H
#define SI_NB_H
#include <stdint.h>

/* La codifica. Antes de crear el hilo de radio, que la usa desde que arranca (O52) */
void nb_si_iniciar(void);

/* En el hilo de radio: lo que toca emitir en esa trama. Lo que sobra hasta el tamaño del bloque, a cero */
const uint8_t *nb_si_mib(uint32_t trama, uint32_t hipertrama);
const uint8_t *nb_si_sib1(uint32_t hipertrama);
const uint8_t *nb_si_sib23(void);            /* no cambia con el tiempo */
#endif
