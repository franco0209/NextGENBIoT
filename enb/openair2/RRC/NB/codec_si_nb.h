/* nextGeNBIot (2026): la información de sistema NB-IoT (MIB-NB, SIB1-NB y SIB2/3-NB) desde la configuración del eNB. */
#ifndef CODEC_SI_NB_H
#define CODEC_SI_NB_H
#include <stddef.h>
#include <stdint.h>
#include "nb_config.h"
#ifdef __cplusplus
extern "C" {
#endif

/* Lo que anuncian el MIB y el SIB1 sobre dónde va lo demás. Con esto lo colocan el MAC y la radio (MAC_NB/config_nb.c) */
enum {
  NB_SI_MIB_BYTES = 5,                       /* 34 bits */
  NB_SI_BYTES = 85,                          /* el bloque del SIB1 y el del SIB2/3: 680 bits. Tras el mensaje, ceros (O8) */
  NB_SI_SIB1 = 10,                           /* schedulingInfoSIB1: 8 repeticiones de 680 bits (TS 36.213, 16.4.1.3) */
  NB_SI_VENTANA = 160, NB_SI_PERIODO = 640,  /* ms: si-WindowLength y si-Periodicity */
  NB_SI_DESFASE = 1, NB_SI_CADA = 4          /* tramas: si-RadioFrameOffset y si-RepetitionPattern */
};

/* Devuelven los bytes del mensaje, o 0 si no cabe. No reservan memoria: el MIB y el SIB1 los vuelve a codificar el hilo de radio */
size_t nb_codec_mib(uint8_t *pdu, size_t max, const nb_ajustes_t *a, uint32_t trama, uint32_t hipertrama);
size_t nb_codec_sib1(uint8_t *pdu, size_t max, const nb_config_t *c, const nb_ajustes_t *a, uint32_t hipertrama);
size_t nb_codec_sib23(uint8_t *pdu, size_t max, const nb_config_t *c, const nb_ajustes_t *a);
#ifdef __cplusplus
}
#endif
#endif
