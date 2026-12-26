/* nextGeNBIot (2026): mensajes RRC de NB-IoT entre ASN.1 (asn1c) y las estructuras del núcleo (nb/rrc/nb_rrc.h). */
#ifndef CODEC_NB_H
#define CODEC_NB_H
#include <stddef.h>
#include <stdint.h>
#include "nb_mac.h"
#include "nb_rrc.h"
#ifdef __cplusplus
extern "C" {
#endif

/* Msg3. 0, o -1 si no es un RRCConnectionRequest-NB bien formado */
int nb_codec_msg3(const uint8_t *sdu, size_t n, nb_rrc_identidad_t *id, uint8_t *causa);

/* UL-DCCH-NB. *asn guarda los datos a los que apunta m: soltarlo con nb_codec_soltar cuando m ya no haga falta. -1 si no
 * se descodifica entero (no hay nada que soltar) */
int nb_codec_ul_dcch(const uint8_t *sdu, size_t n, nb_rrc_ul_t *m, void **asn);
void nb_codec_soltar(void *asn);

/* Bajada. Devuelven los bytes escritos en sdu, o 0 si no cabe o no se puede codificar */
size_t nb_codec_msg4(uint8_t *sdu, size_t max);   /* RRCConnectionSetup-NB, igual para todos los módems */
size_t nb_codec_dl_nas(uint8_t *sdu, size_t max, uint8_t tx, nb_rrc_nas_t nas);
size_t nb_codec_liberacion(uint8_t *sdu, size_t max, uint8_t tx);
/* Paging-NB para n módems (1..NB_CODEC_AVISOS). Lo llama el hilo de radio: no reserva memoria */
enum { NB_CODEC_AVISOS = 16 };
size_t nb_codec_aviso(uint8_t *sdu, size_t max, const nb_mac_aviso_t *a, int n);
#ifdef __cplusplus
}
#endif
#endif
