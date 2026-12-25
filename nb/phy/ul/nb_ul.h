/* nextGeNBIot, núcleo propio: receptor NPUSCH para el código en C del eNB. Un solo receptor, del hilo de radio. */
#ifndef NB_UL_H
#define NB_UL_H
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
  int formato;        /* 1 = datos, 2 = ACK/NACK */
  int tono;           /* 0..11, 15 kHz */
  int qm;             /* formato 1: 1 = BPSK, 2 = QPSK */
  int n_ru, rep;      /* unidades de recurso y repeticiones */
  int rv;             /* 0 o 2 */
  int rnti, pci;
  int tbs;            /* bits */
  int retransmision;  /* mismo bloque que el anterior de ese RNTI: se suma a lo ya recibido */
} nb_ul_concesion_t;

typedef struct {
  int recibido;       /* bloque con CRC correcto, o ACK/NACK con energía suficiente */
  int ack;            /* formato 2 */
  uint8_t bloque[320];/* formato 1, en bytes, sin CRC */
  float snr_db, cfo_hz;
} nb_ul_resultado_t;

/* Muestras I/Q por subtrama: 7680 (por defecto; portadora a +1807,5 kHz) o 1920 (1,92 MS/s; a +457,5 kHz). Devuelve 0, o
 * -1 si no vale. Si cambia, se olvida la recepción en curso */
int nb_ul_muestreo(int muestras);
void nb_ul_empezar(const nb_ul_concesion_t *c);
/* Las muestras I/Q de la subtrama (nb_ul_muestreo). Devuelve 1 cuando hay resultado: bloque recibido o última subtrama */
int nb_ul_subtrama(const int16_t *iq, int trama, int sf, nb_ul_resultado_t *r);

#ifdef __cplusplus
}
#endif
#endif
