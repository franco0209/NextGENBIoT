/* nextGeNBIot, núcleo propio: bajada NB-IoT para el código en C del eNB (TS 36.211 10.2 y 36.212 6.4).
 *
 * Cada subtrama se arma en la rejilla del PRB ancla (14 símbolos por 12 subportadoras) y, al final, nb_dl_colocar la
 * gira (TS 36.211 10.2.8) y la copia en la rejilla LTE que modula el eNB. Separar las dos cosas es lo que permite
 * cambiar después de rejilla (1,92 MS/s) sin tocar los canales.
 *
 * Solo una antena. Ninguna función reserva memoria: todas sirven en el hilo de radio. Los bits van de uno en uno
 * (un byte por bit, 0 o 1), como en el resto del eNB. */
#ifndef NB_DL_H
#define NB_DL_H
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

typedef struct { int16_t re[14][12][2]; } nb_dl_prb_t;   /* [símbolo][subportadora][I, Q] */

typedef struct {
  int pci;            /* 0..503 */
  int modo;           /* modo de operación del MIB-NB: 0 in-band con el mismo PCI, 1 in-band con otro, 2 banda de
                         guarda, 3 standalone. En 0 y 1 los datos saltan también la CRS de LTE del puerto 0 */
  int amp;            /* amplitud de referencia de la rejilla */
  int n_rb, prb;      /* rejilla LTE: ancho de banda en PRB e índice del PRB ancla */
  int fft, cp0, cp;   /* muestras por símbolo y de los prefijos (primer símbolo de cada ranura y los demás) */
  int escala;         /* desplazamiento a la izquierda tras el giro, 0..5 (+6 dB por paso), con saturación */
  int rel13_5;        /* aleatorización de Rel-13.5 en el NPBCH y en los SIB */
  int crs_lte;        /* CRS de LTE del puerto 0 en el PRB ancla (solo in-band) */
} nb_dl_celda_t;

/* Prepara las tablas de la celda y vacía la máquina de estados. Devuelve 0, o -1 si algún parámetro no vale. Llamar
 * antes que lo demás, al iniciar el PHY */
int nb_dl_configurar(const nb_dl_celda_t *c);
int nb_dl_configurada(void);

/* ---- Máquina de estados (transmisor.hpp): las órdenes del MAC y una llamada por subtrama. Los punteros tienen que
 * seguir valiendo mientras dure la transmisión: se leen al codificar, como en OAI. Un solo hilo. */
enum { NB_DL_RAR = 0, NB_DL_DATOS = 1 };   /* los dos NPDSCH: RAR (Msg2) y datos del UE (Msg4 incluido) */
#define NB_DL_HECHO_RAR 1

/* SIB1-NB: tbs en bits; scheduling_info es schedulingInfoSIB1 del MIB (0..11) */
void nb_dl_sib1(const uint8_t *pdu, int tbs, int scheduling_info);
/* SIB2/3-NB: nsf subtramas (2 u 8). Con pdu nulo solo se olvida el contenido */
void nb_dl_sib23(const uint8_t *pdu, int tbs, int nsf);
/* DCI (N0, N1 o N1 de RAR) con agregación 2: bits de la DCI, el RNTI que enmascara el CRC y R repeticiones. desde_k0:
 * subtramas (de cualquier clase) entre k0, el inicio del espacio de búsqueda, y la próxima llamada a nb_dl_subtrama; 0 si
 * empieza ahí. La aleatorización se reinicia cada 4 subtramas de NPDCCH contadas desde k0 (TS 36.211 10.2.5.2, O21) */
void nb_dl_dci(uint16_t rnti, const uint8_t *pdu, int bits, int repeticiones, int desde_k0);
/* NPDSCH: nsf subtramas por bloque y repeticiones; empieza en la próxima subtrama libre */
void nb_dl_npdsch(int canal, uint16_t rnti, const uint8_t *pdu, int tbs, int nsf, int repeticiones);
void nb_dl_npdsch_cancelar(int canal);
/* Cambia el RNTI con el que se aleatoriza el NPDSCH en curso. Como en OAI: una DCI de RAR nueva cambia el del RAR que
 * aún se está mandando (O20) */
void nb_dl_npdsch_rnti(int canal, uint16_t rnti);
/* Arma la subtrama sf de la trama con lo que toque (NPSS, NSSS, NPBCH con el MIB que haya, SIB, NPDCCH, NPDSCH, NRS y
 * CRS de LTE) y la coloca en la rejilla LTE de esa subtrama. Devuelve NB_DL_HECHO_RAR si el RAR estaba en curso y
 * le tocaba la subtrama, o -1 sin configurar */
int nb_dl_subtrama(int trama, int sf, const uint8_t *mib, int32_t *lte);

/* ---- Piezas sueltas (las usa la máquina de estados; aquí, para las pruebas) */

void nb_dl_npss(nb_dl_prb_t *g);                       /* subtrama 5 */
void nb_dl_nsss(nb_dl_prb_t *g, int trama);            /* subtrama 9 de las tramas pares */
void nb_dl_nrs(nb_dl_prb_t *g, int sf);                /* NRS del puerto 2000 en los símbolos 5, 6, 12 y 13 */
void nb_dl_crs_lte(nb_dl_prb_t *g, int sf, int solo_simbolo0);   /* CRS de LTE del puerto 0, dentro del PRB ancla */

/* MIB-NB: 34 bits en 5 bytes, el primero en el bit más significativo. Si trama % 64 == 0 (y mib no es nulo) codifica el
 * MIB; manda el bloque (trama % 64) / 8 del último codificado. rel13_5: aleatorización por símbolo de Rel-13.5 */
void nb_dl_npbch(nb_dl_prb_t *g, const uint8_t *mib, int trama, int rel13_5);

/* NPDSCH: CRC24A, código convolucional y adaptación de tasa a n bits */
void nb_dl_codificar_npdsch(const uint8_t *tb, int bytes, uint8_t *e, int n);
/* NPDCCH: CRC16 enmascarado con el RNTI, código convolucional y adaptación de tasa a n bits */
void nb_dl_codificar_dci(const uint8_t *dci, int bits, uint16_t rnti, uint8_t *e, int n);
/* c_init de la aleatorización. NPDSCH (10.2.3.1): n_RNTI 2^14 + (n_f mod 2) 2^13 + (n_s/2) 2^9 + N_ID; los SIB de
 * Rel-13.5 (sib_rel13_5), n_RNTI 2^15 + (N_ID + 1)((n_f mod 61) + 1). NPDCCH (10.2.5.4): (n_s/2) 2^9 + N_ID */
uint32_t nb_dl_cinit_npdsch(int rnti, int trama, int sf, int sib_rel13_5);
uint32_t nb_dl_cinit_npdcch(int sf);
/* s = e xor c(0..n-1), con c la secuencia de TS 36.211 7.2 iniciada en c_init. s puede ser e */
void nb_dl_aleatorizar(const uint8_t *e, uint8_t *s, int n, uint32_t c_init);
/* QPSK desde el símbolo l_inicio en las subportadoras [k0, k1), saltando las señales de referencia del modo. Suma
 * sobre lo que haya. Devuelve los bits consumidos */
int nb_dl_mapear(nb_dl_prb_t *g, const uint8_t *bits, int l_inicio, int k0, int k1);

/* Gira la rejilla de la subtrama sf y la escribe en el PRB ancla de la rejilla LTE de esa subtrama (14 símbolos de
 * fft elementos, uno por subportadora) */
void nb_dl_colocar(const nb_dl_prb_t *g, int sf, int32_t *lte);

#ifdef __cplusplus
}
#endif
#endif
