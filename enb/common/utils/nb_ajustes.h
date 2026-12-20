/*
 * nextGeNBIot (2026): ajustes NB-IoT del fork de Narrowcast-NB, leídos UNA sola vez.
 *
 * Sustituyen las ~80 lecturas de getenv("OAI_NB_*") que el fork repartió por PHY, MAC, RRC y la radio,
 * algunas en rutas de tiempo real (decodificación de NPUSCH, cada repetición de NPDCCH).
 *
 * Etapa E4a de docs/plan.md: SOLO centraliza. Cada campo conserva exactamente el significado que tenía
 * la variable en el fork (8bb4c94):
 *   - «activa» = la variable está definida, con cualquier valor (como getenv(...) != NULL);
 *   - los valores numéricos se leen con atoi()/atof(), como antes;
 *   - OAI_NB_REL135 y OAI_NB_CRS solo cuentan si valen exactamente "1".
 * Valores usados en campo el 16-12-2026: docs/referencia-campo.md, §3.
 *
 * Es solo cabecera a propósito: no cambia la lista de compilación (E2 la rehace) y funciona igual en las
 * pruebas del fork que compilan fragmentos sueltos. Cada unidad de compilación lee el entorno la primera vez
 * que lo necesita (pthread_once); el entorno no cambia durante la ejecución, así que todas ven lo mismo.
 */
#ifndef NB_AJUSTES_H
#define NB_AJUSTES_H

#include <pthread.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
  /* Capa física, enlace descendente */
  int opmode;          /* OAI_NB_OPMODE: 0 = in-band mismo PCI (si no se define), 2 = "guardband", 3 = "standalone" */
  int lte_crs;         /* OAI_NB_CRS == "1": transmitir CRS LTE (solo in-band; el PHY lo anula en los otros modos) */
  int rel13_5;         /* OAI_NB_REL135 == "1": aleatorización de NPDSCH de SIB según Rel-13.5.0 */
  int tx_shift;        /* OAI_NB_TX_SHIFT: escala digital antes de la IFFT, 0..5 (+6 dB por paso); 0 si no se define */
  const char *tx4;     /* OAI_NB_TX4 tal cual (nb_tx_lead() exige "1"): adelanto de TX de 4 subtramas */
  int npdcch_persf;    /* OAI_NB_NPDCCH_PERSF: recodificar el NPDCCH en cada subtrama (experimento) */
  /* Capa física, enlace ascendente */
  int ul_1807;         /* OAI_NB_UL_1807: redemodular el Msg3 a +1807,5 kHz (25 PRB, FFT 512) */
  double ul_cfo;       /* OAI_NB_UL_CFO: corrección de frecuencia de subida en Hz; 0 si no se define */
  int turbo2;          /* OAI_NB_TURBO2: segundo decodificador turbo para bloques cortos */
  const char *ul_dump; /* OAI_NB_UL_DUMP: archivo de volcado IQ de subida, o NULL */
  int ul_dump_max;     /* OAI_NB_UL_DUMP_MAX: máximo de subtramas volcadas; 4000 si no se define */
  /* MAC y RRC */
  int fix16;           /* OAI_NB_FIX16: paquete de arreglos de MAC, RA, HARQ, RLC y NPRACH */
  int nosup;           /* OAI_NB_NOSUP: apaga el supervisor de FIX16 */
  int uss_g8;          /* OAI_NB_USS_G8: espacio de búsqueda USS con G = 8 */
  int cp_ciot;         /* OAI_NB_CP_CIOT: NAS del Initial Context Setup por SRB1bis, sin DRB */
  int msg3_mcs;        /* OAI_NB_MSG3_MCS: MCS del Msg3; 2 si no se define */
  int rar_all;         /* OAI_NB_RAR_ALL: responder a los 12 RAPID (experimento) */
  int rar_r16;         /* OAI_NB_RAR_R16: R = Rmax en el RAR (experimento) */
  int rar_rep_def;     /* OAI_NB_RAR_REP definida ... */
  int rar_rep;         /* ... y su valor (atoi) */
  int rar_adj;         /* OAI_NB_RAR_ADJ: subtramas extra antes del NPDSCH del RAR; 0 si no se define */
  int rar_lead;        /* OAI_NB_RAR_LEAD: anticipación del planificador del RAR; 0 si no se define */
  /* Ganchos de prueba sin radio (oráculo DL de acceso) */
  int fake_msg1_def;   /* OAI_NB_FAKE_MSG1 definida ... */
  int fake_msg1;       /* ... subtrama en la que se inyecta el Msg1 */
  int fake_msg1b_def;  /* OAI_NB_FAKE_MSG1B definida ... */
  int fake_msg1b;      /* ... subtrama del segundo Msg1 */
  int fake_msg3;       /* OAI_NB_FAKE_MSG3: inyectar el Msg3 y dar por recibido el ACK del Msg4 */
} nb_ajustes_t;

static nb_ajustes_t nb_ajustes_tu __attribute__((unused));
static pthread_once_t nb_ajustes_una __attribute__((unused)) = PTHREAD_ONCE_INIT;

static inline int nb_ajustes_es_uno(const char *v) { return v && strcmp(v, "1") == 0; }

static void nb_ajustes_cargar(void) __attribute__((unused));
static void nb_ajustes_cargar(void)
{
  nb_ajustes_t *a = &nb_ajustes_tu;
  const char *v;

  v = getenv("OAI_NB_OPMODE");
  a->opmode = (v && strcmp(v, "guardband") == 0) ? 2 : (v && strcmp(v, "standalone") == 0) ? 3 : 0;
  a->lte_crs = nb_ajustes_es_uno(getenv("OAI_NB_CRS"));
  a->rel13_5 = nb_ajustes_es_uno(getenv("OAI_NB_REL135"));
  v = getenv("OAI_NB_TX_SHIFT");
  a->tx_shift = v ? atoi(v) : 0;
  if (a->tx_shift < 0) a->tx_shift = 0;
  if (a->tx_shift > 5) a->tx_shift = 5;
  a->tx4 = getenv("OAI_NB_TX4");
  a->npdcch_persf = getenv("OAI_NB_NPDCCH_PERSF") != NULL;

  a->ul_1807 = getenv("OAI_NB_UL_1807") != NULL;
  v = getenv("OAI_NB_UL_CFO");
  a->ul_cfo = v ? atof(v) : 0;
  a->turbo2 = getenv("OAI_NB_TURBO2") != NULL;
  a->ul_dump = getenv("OAI_NB_UL_DUMP");
  v = getenv("OAI_NB_UL_DUMP_MAX");
  a->ul_dump_max = v ? atoi(v) : 4000;

  a->fix16 = getenv("OAI_NB_FIX16") != NULL;
  a->nosup = getenv("OAI_NB_NOSUP") != NULL;
  a->uss_g8 = getenv("OAI_NB_USS_G8") != NULL;
  a->cp_ciot = getenv("OAI_NB_CP_CIOT") != NULL;
  v = getenv("OAI_NB_MSG3_MCS");
  a->msg3_mcs = v ? atoi(v) : 2;
  a->rar_all = getenv("OAI_NB_RAR_ALL") != NULL;
  a->rar_r16 = getenv("OAI_NB_RAR_R16") != NULL;
  v = getenv("OAI_NB_RAR_REP");
  a->rar_rep_def = v != NULL;
  a->rar_rep = v ? atoi(v) : 0;
  v = getenv("OAI_NB_RAR_ADJ");
  a->rar_adj = v ? atoi(v) : 0;
  v = getenv("OAI_NB_RAR_LEAD");
  a->rar_lead = v ? atoi(v) : 0;

  v = getenv("OAI_NB_FAKE_MSG1");
  a->fake_msg1_def = v != NULL;
  a->fake_msg1 = v ? atoi(v) : 0;
  v = getenv("OAI_NB_FAKE_MSG1B");
  a->fake_msg1b_def = v != NULL;
  a->fake_msg1b = v ? atoi(v) : 0;
  a->fake_msg3 = getenv("OAI_NB_FAKE_MSG3") != NULL;
}

/* Ajustes vigentes. Barato: tras la primera llamada solo comprueba pthread_once. */
static inline const nb_ajustes_t *nb_ajustes(void) __attribute__((unused));
static inline const nb_ajustes_t *nb_ajustes(void)
{
  pthread_once(&nb_ajustes_una, nb_ajustes_cargar);
  return &nb_ajustes_tu;
}

/* Atajo para la condición más repetida del fork: FIX16 activo y su supervisor no apagado. */
static inline int nb_supervisor(void) __attribute__((unused));
static inline int nb_supervisor(void)
{
  const nb_ajustes_t *a = nb_ajustes();
  return a->fix16 && !a->nosup;
}

#endif
