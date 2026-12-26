/*
 * nextGeNBIot (2026): ajustes NB-IoT del eNB, en un solo lugar.
 *
 * Sustituyen las ~80 lecturas de getenv("OAI_NB_*") que el fork de Narrowcast-NB repartió por PHY, MAC,
 * RRC y la radio (docs/plan.md, E4).
 *  - Valores por defecto: los usados en campo el 16-12-2026 con el SIM7000G (compose.fix21.yaml),
 *    en nb_ajustes.c. Ver docs/referencia-campo.md, §3.
 *  - Se pueden cambiar en el .conf, en la sección opcional NB_IoT_ajustes (nb/config la lee al arrancar,
 *    antes de que empiecen los hilos de PHY y MAC). Las variables de entorno OAI_NB_* ya no se leen.
 *  - Desde E4c, lo que en campo siempre estuvo activo (fix16 y su supervisor) ya no es opcional, y los
 *    experimentos que nunca se usaron (NPDCCH por subtrama, variantes del RAR) se quitaron del código.
 */
#ifndef NB_AJUSTES_H
#define NB_AJUSTES_H

typedef struct {
  /* Capa física, enlace descendente */
  int opmode;          /* modo de operación: 0 = in-band mismo PCI, 2 = guard-band, 3 = standalone */
  int lte_crs;         /* transmitir CRS LTE (solo in-band; el PHY lo anula en los otros modos) */
  int rel13_5;         /* aleatorización de NPDSCH de SIB según Rel-13.5.0 */
  int tx_shift;        /* escala digital antes de la IFFT, 0..5 (+6 dB por paso) */
  int tx_lead4;        /* adelanto de TX de 4 subtramas (FDD, un hilo; ver nb_tx_lead()) */
  /* Capa física, enlace ascendente */
  int ul_receptor;     /* receptor NPUSCH: 0 = heredado, 1 = nuevo (nb/phy/ul), 2 = ambos */
  double ul_cfo;       /* corrección de frecuencia de subida, Hz */
  int ul_en_nprach;    /* datos de subida por un tono fuera del NPRACH, tambien mientras dura (docs/mac.md) */
  int ul_adaptativa;   /* duracion de las concesiones de subida segun la SNR medida (nb/mac/subida.hpp) */
  int turno_sin_ack;   /* si no se oye el ACK del Msg4, un turno de subida por si el modem ya esta conectado (O46) */
  int turbo2;          /* segundo decodificador turbo para bloques cortos (Msg3) */
  const char *ul_dump; /* depuración: archivo de volcado IQ de subida, o NULL */
  int ul_dump_max;     /* depuración: máximo de subtramas volcadas */
  /* MAC y RRC */
  int uss_g8;          /* espacio de búsqueda USS con G = 8 */
  int cp_ciot;         /* NAS del Initial Context Setup por SRB1bis, sin DRB (eNB solo CP-CIoT) */
  int msg3_mcs;        /* MCS del Msg3 */
  int inactividad;     /* segundos sin datos para dormir a un modem: 0, nunca */
  int paging;          /* avisar a los modems dormidos cuando los llama el MME: 0, no; 1, 2, 4 u 8, repeticiones de la DCI (SIB2) */
  /* Ganchos de prueba sin radio (oráculo DL de acceso) */
  int fake_msg1_def;   /* inyectar un Msg1 ... */
  int fake_msg1;       /* ... en esta subtrama */
  int fake_msg1b_def;  /* inyectar un segundo Msg1 ... */
  int fake_msg1b;      /* ... en esta subtrama */
  int hsfn_inicial;    /* H-SFN al arrancar, para probar la vuelta de la hipertrama sin esperar 3 horas */
  int fake_msg3;       /* inyectar el Msg3 y dar por recibido el ACK del Msg4 */
} nb_ajustes_t;

/* Ajustes vigentes. Solo el arranque (lte-softmodem.c) los modifica, antes de crear los hilos. */
extern nb_ajustes_t nb_ajustes_vigentes;

static inline const nb_ajustes_t *nb_ajustes(void) { return &nb_ajustes_vigentes; }

/* Escribe en la salida estándar los ajustes vigentes (una línea). */
void nb_ajustes_registrar(void);

#endif
