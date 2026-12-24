/* nextGeNBIot, núcleo propio: capa de radio del eNB para el código en C (docs/capa-radio.md).
 *
 * Un solo hilo. En cada subtrama n: lee sus muestras, busca preámbulos, atiende el NPUSCH que toque, da el turno al MAC,
 * que contesta con lo que hay que emitir y escuchar en n+4, arma esa subtrama y la entrega a la radio. */
#ifndef NB_RADIO_H
#define NB_RADIO_H
#include <stdint.h>
#include "nb_mac.h"
#ifdef __cplusplus
extern "C" {
#endif

/* Lo que ha llegado en una subtrama */
typedef struct {
  int n_preambulos, preambulo[4];   /* subportadora inicial de cada uno */
  int trama_preambulo;              /* trama en que empezó el último que se vio, para el RA-RNTI; -1 si ninguno aún */
  int hay_ack, ack;                 /* NPUSCH formato 2. Sin señal suficiente, ack = 0: el MAC repite */
  uint16_t rnti_ack;
  const uint8_t *bloque;            /* NPUSCH formato 1 recibido, o nulo */
  int bytes;
  uint16_t rnti_bloque;
  int medido, bien;                 /* ha terminado una escucha de datos: con qué SNR, y si llegó el bloque */
  float snr_db;
  uint16_t rnti_medido;
} nb_radio_recibido_t;

enum { NB_RADIO_ERROR, NB_RADIO_INFO, NB_RADIO_SALIDA };   /* SALIDA: tal cual a la salida estándar */

/* Lo que la capa pide al resto del eNB */
typedef struct {
  /* Turno del MAC en la subtrama t (0..1024*10240-1, hipertramas incluidas). La orden es para t+4 y sus punteros valen
   * hasta el turno siguiente; los del MIB y el SIB1, hasta que se cambien */
  const nb_mac_orden_t *(*turno)(uint32_t t, const nb_radio_recibido_t *r);
  void (*registro)(int nivel, const char *linea);
  void (*idft)(int16_t *entrada, int16_t *salida, int escala);   /* de 512 (25 PRB) o 128 puntos (6 PRB) */
} nb_radio_entorno_t;

/* El receptor NPUSCH heredado de OAI, solo para compararlo con el nuevo en el campo (docs/subida.md) */
typedef struct {
  void (*empezar)(int formato, int msg3, int mcs, int i_ru, int i_rep, int tono, int rv, int rnti, int bytes);
  void (*subtrama)(const int16_t *iq, int trama, int sf);
  int (*resultado)(int formato, uint8_t *bytes, int n);   /* de esa subtrama: 1 bloque o ACK, 2 NACK, 0 nada */
  int (*activo)(void);
} nb_radio_heredado_t;

typedef struct {
  int n_rb, pci;                /* 25 PRB a 7,68 MS/s o 6 a 1,92 */
  int modo, crs_lte, rel13_5, tx_escala;
  int adelanto;                 /* subtramas entre lo último leído y lo que se entrega: 4, o 3 */
  int hsfn_inicial;
  int ul_en_nprach;             /* seguir escuchando durante el NPRACH los tonos que no ocupa */
  int nuevo;                    /* usar el receptor NPUSCH propio */
  const nb_radio_heredado_t *heredado;   /* o nulo */
  const char *volcado;          /* archivo para la I/Q de subida, o nulo */
  int volcado_max;              /* subtramas */
} nb_radio_config_t;

/* 0, o -1 si la celda no vale */
int nb_radio_configurar(const nb_radio_config_t *c, const nb_radio_entorno_t *e);
/* Del SIB2 y el MIB, antes de nb_radio_correr: NPRACH (ms y subportadoras de 3,75 kHz), Rmax del espacio de búsqueda del
 * acceso y schedulingInfoSIB1 */
void nb_radio_acceso(int periodo, int inicio, int sc_inicial, int num_sc, int rmax, int sib1);
int nb_radio_tono_libre(void);  /* tono de 15 kHz fuera del NPRACH y lo más lejos posible, o -1 */

typedef struct {
  void *quien;
  int (*leer)(void *quien, int64_t *marca, int32_t *iq, int n);    /* cuántas muestras ha leído */
  int (*emitir)(void *quien, int64_t marca, int32_t *iq, int n);   /* cuántas ha aceptado */
  int avance;                   /* muestras que se adelanta la emisión (tx_sample_advance) */
  int escala;                   /* desplazamiento a la izquierda de las muestras (iq_txshift) */
} nb_radio_equipo_t;

/* El bucle. Vuelve con NULL si *salir deja de ser 0, o con el motivo si la radio falla */
const char *nb_radio_correr(const nb_radio_equipo_t *q, volatile int *salir);

#ifdef __cplusplus
}
#endif
#endif
