/*
 * nextGeNBIot (2026): ajustes NB-IoT del eNB, en un solo lugar.
 *
 * Sustituyen las ~80 lecturas de getenv("OAI_NB_*") que el fork de Narrowcast-NB repartió por PHY, MAC,
 * RRC y la radio (docs/plan.md, E4).
 *  - Valores por defecto: los usados en campo el 16-12-2026 con el SIM7000G (compose.fix21.yaml),
 *    en nb_ajustes.c. Ver docs/referencia-campo.md, §3.
 *  - Se pueden cambiar en el .conf, en la sección opcional NB_IoT_ajustes (enb_config.c la lee al arrancar,
 *    antes de que empiecen los hilos de PHY y MAC). Las variables de entorno OAI_NB_* ya no se leen.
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
  int npdcch_persf;    /* experimento: recodificar el NPDCCH en cada subtrama */
  /* Capa física, enlace ascendente */
  int ul_1807;         /* redemodular el Msg3 a +1807,5 kHz (25 PRB, FFT 512) */
  double ul_cfo;       /* corrección de frecuencia de subida, Hz */
  int turbo2;          /* segundo decodificador turbo para bloques cortos (Msg3) */
  const char *ul_dump; /* depuración: archivo de volcado IQ de subida, o NULL */
  int ul_dump_max;     /* depuración: máximo de subtramas volcadas */
  /* MAC y RRC */
  int fix16;           /* paquete de arreglos de MAC, RA, HARQ, RLC y NPRACH del fork */
  int nosup;           /* apaga el supervisor de fix16 */
  int uss_g8;          /* espacio de búsqueda USS con G = 8 */
  int cp_ciot;         /* NAS del Initial Context Setup por SRB1bis, sin DRB (eNB solo CP-CIoT) */
  int msg3_mcs;        /* MCS del Msg3 */
  int rar_all;         /* experimento: responder a los 12 RAPID */
  int rar_r16;         /* experimento: R = Rmax en el RAR */
  int rar_rep_def;     /* experimento: fijar las repeticiones del RAR ... */
  int rar_rep;         /* ... a 2^rar_rep */
  int rar_adj;         /* experimento: subtramas extra antes del NPDSCH del RAR */
  int rar_lead;        /* experimento: anticipación del planificador del RAR */
  /* Ganchos de prueba sin radio (oráculo DL de acceso) */
  int fake_msg1_def;   /* inyectar un Msg1 ... */
  int fake_msg1;       /* ... en esta subtrama */
  int fake_msg1b_def;  /* inyectar un segundo Msg1 ... */
  int fake_msg1b;      /* ... en esta subtrama */
  int fake_msg3;       /* inyectar el Msg3 y dar por recibido el ACK del Msg4 */
} nb_ajustes_t;

/* Ajustes vigentes. Solo enb_config.c los modifica, al arrancar. */
extern nb_ajustes_t nb_ajustes_vigentes;

static inline const nb_ajustes_t *nb_ajustes(void) { return &nb_ajustes_vigentes; }

/* La condición más repetida del fork: fix16 activo y su supervisor no apagado. */
static inline int nb_supervisor(void) { return nb_ajustes_vigentes.fix16 && !nb_ajustes_vigentes.nosup; }

/* Escribe en la salida estándar los ajustes vigentes (una línea). */
void nb_ajustes_registrar(void);

#endif
