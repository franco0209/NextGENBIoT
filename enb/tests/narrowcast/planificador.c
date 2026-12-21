/* nextGeNBIot: qué emite la bajada en cada subtrama según las órdenes del MAC, conducida por las mismas funciones que
 * usa el eNB (handle_nfapi_dlsch_pdu_NB_IoT, generate_eNB_dlsch_params_NB_IoT, generate_eNB_ulsch_params_NB_IoT y
 * phy_procedures_eNB_TX). Fija el comportamiento de las máquinas de estado de SIB1, SIB2/3, NPDCCH y NPDSCH, y el
 * espaciado de subportadora que el RAR deja para el Msg3. Se enlaza con el eNB (planificador.py).
 *
 * Argumentos: PCI modo crs rel13_5. Para cada schedulingInfoSIB1 (0..11) simula 160 tramas con órdenes al azar y
 * escribe en la salida estándar original una línea:  huella PCI modo crs rel13_5 info SIB1 resto
 * con la huella de las subtramas de SIB1 (TS 36.213 16.4.1.3) y la del resto.
 * No pide lo que OAI hacía mal (docs/correcciones.md): O16 y O18 los comprueba nb/pruebas/transmisor.cpp; O20, este mismo
 * programa con un quinto argumento cualquiera. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <execinfo.h>
#include <signal.h>
#include "PHY/defs.h"
#include "PHY/extern.h"
#include "PHY/LTE_TRANSPORT/proto_NB_IoT.h"
#include "SCHED/defs.h"
#include "SCHED/defs_NB_IoT.h"
#include "SCHED/IF_Module_L1_primitives_NB_IoT.h"
#include "UTIL/LOG/log.h"
#include "nb_ajustes.h"

/* Si el eNB configura la bajada al iniciarse el PHY, se llama igual que él; si no, la configura la primera subtrama */
extern void nb_bajada_configurar(PHY_VARS_eNB *eNB) __attribute__((weak));

static uint64_t estado_azar;
static uint32_t azar(void)
{
  estado_azar ^= estado_azar << 13;
  estado_azar ^= estado_azar >> 7;
  estado_azar ^= estado_azar << 17;
  return (uint32_t)(estado_azar >> 16);
}

static void sumar(uint64_t *h, const void *p, size_t n)
{
  const uint8_t *b = p;
  for (size_t i = 0; i < n; i++) *h = (*h ^ b[i]) * 1099511628211ull;
}

/* TS 36.213 16.4.1.3: subtrama 4 de tramas alternas, 16 tramas desde la de inicio, cada 256/repeticiones tramas */
static int es_sib1(int pci, int info, int trama, int sf)
{
  const int rep = info % 3 == 0 ? 4 : info % 3 == 1 ? 8 : 16, periodo = 256 / rep;
  const int inicio = rep == 4 ? 16 * (pci % 4) : rep == 8 ? 16 * (pci % 2) : pci % 2;
  const int t = trama % periodo;
  return sf == 4 && t >= inicio && t < inicio + 16 && (t - inicio) % 2 == 0;
}

static const int TBS[] = {16, 24, 32, 40, 56, 72, 88, 104, 120, 136, 144, 152, 176, 208, 224, 256, 280, 296,
                          328, 344, 376, 392, 408, 424, 440, 456, 472, 504, 536, 568, 584, 616, 648, 680};
#define NTBS ((int)(sizeof TBS / sizeof TBS[0]))

/* Si OAI se cae, dónde y en qué subtrama */
static volatile int en_info = -1, en_k = -1;
static void caida(int s)
{
  void *pila[32];
  char texto[64];
  const int n = backtrace(pila, 32), l = snprintf(texto, sizeof texto, "caída %d en info %d, subtrama %d\n", s, en_info, en_k);
  if (write(2, texto, (size_t)l) < 0) {}
  backtrace_symbols_fd(pila, n, 2);
  _exit(128 + s);
}

typedef struct { int cuando, rar; nfapi_dl_config_request_pdu_t pdu; uint8_t *sdu; } pendiente_t;

/* O20: una DCI de RAR para otro UE no puede cambiar el RAR del primero, ni si ya se está mandando (caso 0) ni si aún no
 * ha empezado (caso 1, en el que además OAI lo trataba como datos y se caía). Se compara, desde que acaba la segunda DCI,
 * con lo que se emite sin ella. */
static int prueba_o20(PHY_VARS_eNB *eNB, eNB_rxtx_proc_t *proc, const int32_t *antena, int n, FILE *salida)
{
  enum { K = 400 };
  static uint64_t h[2][K];
  static uint8_t rar[96] = {0x45, 0, 0x08};   /* sin más subcabeceras; espaciado del Msg3 = 1 */
  int mal = 0;
  for (int i = 3; i < 96; i++) rar[i] = (uint8_t)azar();
  for (int caso = 0; caso < 2; caso++) {
    const int k_rar = caso == 0 ? 20 : 40, k_otra = caso == 0 ? 60 : 20;
    int espaciado[2] = {0, 0}, distintas = 0, vacias = 0;
    for (int vez = -1; vez < 2; vez++) {   /* -1: de calentamiento; 0: sin la otra DCI; 1: con ella */
      eNB->ulsch_NB_IoT[0]->harq_process->subcarrier_spacing = 7;
      for (int k = 0; k < K; k++) {
        en_info = caso;
        en_k = k;
        proc->frame_tx = proc->frame_rx = 100 + k / 10;
        proc->subframe_tx = proc->subframe_rx = k % 10;
        nfapi_dl_config_request_pdu_t pdu;
        memset(&pdu, 0, sizeof pdu);
        if (k == 5 || (k == k_otra && vez == 1)) {
          pdu.pdu_type = NFAPI_DL_CONFIG_NPDCCH_PDU_TYPE;
          pdu.npdcch_pdu.npdcch_pdu_rel13.rnti_type = 1;
          pdu.npdcch_pdu.npdcch_pdu_rel13.rnti = k == 5 ? 10 : 20;
          generate_eNB_dlsch_params_NB_IoT(eNB, proc, &pdu);
        }
        if (k == k_rar) {
          pdu.pdu_type = NFAPI_DL_CONFIG_NDLSCH_PDU_TYPE;
          nfapi_dl_config_ndlsch_pdu_rel13_t *r = &pdu.ndlsch_pdu.ndlsch_pdu_rel13;
          r->rnti_type = 1;
          r->rnti = 10;
          r->length = 256;
          r->repetition_number = 6;   /* R = 64 */
          r->number_of_subframes_for_resource_assignment = 1;
          handle_nfapi_dlsch_pdu_NB_IoT(eNB, proc, &pdu, rar);
        }
        phy_procedures_eNB_TX(eNB, proc, no_relay, NULL, 0, 0);
        if (vez < 0) continue;
        h[vez][k] = 1469598103934665603ull;
        sumar(&h[vez][k], &antena[(k % 10) * 14 * n], 14 * n * sizeof(int32_t));
      }
      if (vez >= 0) espaciado[vez] = eNB->ulsch_NB_IoT[0]->harq_process->subcarrier_spacing;
    }
    const int desde = (k_otra > k_rar ? k_otra : k_rar) + (caso == 0 ? 10 : 0);
    for (int k = desde; k < K; k++) distintas += h[0][k] != h[1][k];
    /* que haya RAR que comparar: con él, la subtrama no es igual que 200 después */
    for (int k = desde; k < desde + 20; k++) vacias += k % 10 && k % 10 != 5 && h[0][k] == h[0][k + 200];
    const int bien = !distintas && !vacias && espaciado[0] == 1 && espaciado[1] == 1;
    fprintf(salida, "o20 caso %d: %d subtramas distintas, %d sin RAR, espaciado %d %d: %s\n", caso, distintas, vacias,
            espaciado[0], espaciado[1], bien ? "bien" : "MAL");
    fflush(salida);
    mal |= !bien;
  }
  return mal;
}

int __wrap_main(int argc, char **argv)
{
  if (argc != 5 && argc != 6) return 2;
  const int pci = atoi(argv[1]), modo = atoi(argv[2]), crs = atoi(argv[3]), rel = atoi(argv[4]);
  signal(SIGSEGV, caida);
  FILE *salida = fdopen(dup(1), "w");
  FILE *traza = getenv("PLANIFICADOR_TRAZA") ? salida : NULL;   /* una línea por subtrama, para depurar */
  if (!freopen("/dev/null", "w", stdout)) return 2;   /* OAI escribe mucho con printf */
  logInit();
  set_comp_log(PHY, LOG_ERR, LOG_LOW, 1);
  set_comp_log(MAC, LOG_ERR, LOG_LOW, 1);
  nb_ajustes_vigentes.opmode = modo;
  nb_ajustes_vigentes.lte_crs = crs;
  nb_ajustes_vigentes.rel13_5 = rel;
  nb_ajustes_vigentes.tx_shift = 2;

  PHY_VARS_eNB *eNB = calloc(1, sizeof *eNB);
  LTE_DL_FRAME_PARMS *fp = &eNB->frame_parms;
  fp->N_RB_DL = fp->N_RB_UL = 25;
  fp->Ncp = NORMAL;
  fp->Nid_cell = pci;
  fp->nushift = pci % 6;
  fp->nb_antennas_tx = fp->nb_antennas_rx = fp->nb_antenna_ports_eNB = fp->nb_antennas_tx_NB_IoT = 1;
  fp->mode1_flag = 1;
  fp->frame_type = FDD;
  fp->control_region_size = 2;   /* como lte-softmodem.c */
  init_frame_parms(fp, 1);
  const int n = fp->ofdm_symbol_size;
  static int32_t *antenas[1];
  antenas[0] = calloc(10 * 14 * n, sizeof(int32_t));
  eNB->common_vars.txdataF[0] = antenas;
  eNB->ndlsch_SIB1 = new_eNB_dlsch_NB_IoT(1, fp);
  eNB->ndlsch_SIB23 = new_eNB_dlsch_NB_IoT(1, fp);
  eNB->ndlsch_RAR = new_eNB_dlsch_NB_IoT(1, fp);
  eNB->npdcch_DCI = new_eNB_dlcch_NB_IoT(fp);
  eNB->ulsch_NB_IoT[0] = calloc(1, sizeof *eNB->ulsch_NB_IoT[0]);
  eNB->ulsch_NB_IoT[0]->harq_process = calloc(1, sizeof *eNB->ulsch_NB_IoT[0]->harq_process);
  if (nb_bajada_configurar) nb_bajada_configurar(eNB);

  static uint8_t mib[8], sib1[96], sib23[96], bloques[16][96];
  static pendiente_t cola[64];
  int pendientes = 0, bloque = 0, ultimo_sib23 = -1000;
  eNB_rxtx_proc_t proc;
  memset(&proc, 0, sizeof proc);
  eNB->npbch.pdu = mib;

  if (argc == 6) {
    estado_azar = 0x9E3779B97F4A7C15ull;
    return prueba_o20(eNB, &proc, antenas[0], n, salida);
  }

  int rar_hasta = -1;   /* hasta cuándo puede haber un RAR pendiente o en curso */
  for (int info = 0; info < 12; info++) {
    estado_azar = 0x9E3779B97F4A7C15ull ^ ((uint64_t)pci << 32) ^ ((uint64_t)modo << 24) ^ ((uint64_t)crs << 20) ^
                  ((uint64_t)rel << 16) ^ (uint64_t)info;
    for (int i = 0; i < 8; i++) azar();
    uint64_t h_sib1 = 1469598103934665603ull, h_resto = h_sib1;
    ultimo_sib23 = -1000;
    rar_hasta -= 1600;
    for (size_t i = 0; i < sizeof sib1; i++) sib1[i] = (uint8_t)azar();
    nfapi_dl_config_request_pdu_t pdu;
    memset(&pdu, 0, sizeof pdu);
    pdu.pdu_type = NFAPI_DL_CONFIG_NDLSCH_PDU_TYPE;
    pdu.ndlsch_pdu.ndlsch_pdu_rel13.rnti_type = 0;
    pdu.ndlsch_pdu.ndlsch_pdu_rel13.rnti = 65535;
    pdu.ndlsch_pdu.ndlsch_pdu_rel13.repetition_number = info;
    handle_nfapi_dlsch_pdu_NB_IoT(eNB, &proc, &pdu, sib1);

    const int inicio = (1000 + 160 * info) % 1024;   /* cruza la trama 1023 */
    for (int k = 0; k < 1600; k++) {
      const int trama = (inicio + k / 10) % 1024, sf = k % 10;
      en_info = info;
      en_k = k;
      proc.frame_tx = proc.frame_rx = trama;
      proc.subframe_tx = proc.subframe_rx = sf;
      if (sf == 0 && azar() % 8 == 0)
        for (int i = 0; i < 5; i++) mib[i] = (uint8_t)azar();
      if (sf == 0 && azar() % 16 == 0) sib1[azar() % sizeof sib1] ^= (uint8_t)(1 + azar() % 255);
      if (azar() % 120 == 0) {   /* SIB2/3 */
        for (size_t i = 0; i < sizeof sib23; i++) sib23[i] = (uint8_t)azar();
        memset(&pdu, 0, sizeof pdu);
        pdu.pdu_type = NFAPI_DL_CONFIG_NDLSCH_PDU_TYPE;
        pdu.ndlsch_pdu.ndlsch_pdu_rel13.rnti_type = 1;
        pdu.ndlsch_pdu.ndlsch_pdu_rel13.rnti = 65535;
        pdu.ndlsch_pdu.ndlsch_pdu_rel13.length = TBS[azar() % NTBS];
        pdu.ndlsch_pdu.ndlsch_pdu_rel13.number_of_subframes_for_resource_assignment = azar() % 2 ? 2 : 8;
        /* OAI lee un SIB2/3 nulo si llega antes de su primera subtrama y se cae: el nulo, solo lejos del anterior */
        const int nulo = azar() % 10 == 0 && k - ultimo_sib23 > 60;
        handle_nfapi_dlsch_pdu_NB_IoT(eNB, &proc, &pdu, nulo ? NULL : sib23);
        if (traza) fprintf(traza, "ev %d sib23 nulo=%d tbs=%d nsf=%d\n", k, nulo, pdu.ndlsch_pdu.ndlsch_pdu_rel13.length, pdu.ndlsch_pdu.ndlsch_pdu_rel13.number_of_subframes_for_resource_assignment);
        if (!nulo) ultimo_sib23 = k;
      }
      if (azar() % 40 == 0) {   /* una DCI: RAR, datos o subida */
        int clase = azar() % 3;
        if (clase == 0 && k <= rar_hasta) clase = 2;   /* otra DCI de RAR con uno a medias: OAI lo estropeaba (O20) */
        if (clase < 2) {
          memset(&pdu, 0, sizeof pdu);
          pdu.pdu_type = NFAPI_DL_CONFIG_NPDCCH_PDU_TYPE;
          nfapi_dl_config_npdcch_pdu_rel13_t *d = &pdu.npdcch_pdu.npdcch_pdu_rel13;
          d->dci_format = 0;
          d->rnti_type = clase == 0 ? 1 : (azar() % 2 ? 0 : 2);
          d->rnti = clase == 0 ? 1 + azar() % 60 : 0x101 + azar() % 100;
          d->scheduling_delay = azar() % 8;
          d->resource_assignment = azar() % 8;
          d->mcs = azar() % 13;
          d->repetition_number = azar() % 16;
          d->new_data_indicator = azar() % 2;
          d->harq_ack_resource = azar() % 16;
          /* Rmax 16 para el RAR y los datos con rnti_type 0, 4 para los demás: R = 0 no lo manda el MAC (O19) */
          d->dci_subframe_repetition_number = azar() % (d->rnti_type == 2 ? 3 : 4);
          if (d->rnti_type != 2) d->dci_subframe_repetition_number %= 2;   /* R = 2 o 4: OAI fallaba con más (O16) */
          generate_eNB_dlsch_params_NB_IoT(eNB, &proc, &pdu);
          if (traza) fprintf(traza, "ev %d dci clase=%d rnti=%d tipo=%d rep=%d\n", k, clase, d->rnti, d->rnti_type, d->dci_subframe_repetition_number);
          if (pendientes < 64) {   /* el NPDSCH llega unas subtramas después, como lo programa el MAC */
            pendiente_t *p = &cola[pendientes++];
            memset(p, 0, sizeof *p);
            p->cuando = k + 1 + azar() % 20;
            p->rar = clase == 0;
            p->pdu.pdu_type = NFAPI_DL_CONFIG_NDLSCH_PDU_TYPE;
            nfapi_dl_config_ndlsch_pdu_rel13_t *r = &p->pdu.ndlsch_pdu.ndlsch_pdu_rel13;
            r->rnti_type = 1;
            r->rnti = d->rnti;
            r->length = TBS[azar() % NTBS];
            r->repetition_number = azar() % 7;   /* 1..64 */
            r->number_of_subframes_for_resource_assignment = 1 + azar() % 10;
            /* Con varias subtramas, R <= 4: OAI cortaba el bloque con más (O18). Con una, hasta 64 */
            if (r->number_of_subframes_for_resource_assignment > 1) r->repetition_number %= 3;
            if (p->rar)
              rar_hasta = p->cuando + 20 + 3 * (1 << r->repetition_number) * r->number_of_subframes_for_resource_assignment;
            p->sdu = bloques[bloque++ % 16];
            for (int i = 0; i < 96; i++) p->sdu[i] = (uint8_t)azar();
            if (p->rar) p->sdu[0] = (uint8_t)(azar() & 0x7F);   /* cabecera MAC del RAR sin más subcabeceras */
          }
        } else {
          nfapi_hi_dci0_request_pdu_t ul;
          memset(&ul, 0, sizeof ul);
          ul.pdu_type = NFAPI_HI_DCI0_NPDCCH_DCI_PDU_TYPE;
          nfapi_hi_dci0_npdcch_dci_pdu_rel13_t *d = &ul.npdcch_dci_pdu.npdcch_dci_pdu_rel13;
          d->rnti = 0x100 + azar() % 100;
          d->subcarrier_indication = azar() % 64;
          d->resource_assignment = azar() % 8;
          d->scheduling_delay = azar() % 4;
          d->mcs = azar() % 16;
          d->redudancy_version = azar() % 2;
          d->repetition_number = azar() % 8;
          d->new_data_indicator = azar() % 2;
          d->dci_subframe_repetition_number = azar() % 3;   /* Rmax 4 */
          generate_eNB_ulsch_params_NB_IoT(eNB, &proc, &ul);
          if (traza) fprintf(traza, "ev %d dci0 rnti=%d rep=%d\n", k, d->rnti, d->dci_subframe_repetition_number);
        }
      }
      for (int i = 0; i < pendientes;) {
        pendiente_t *p = &cola[i];
        if (p->cuando != k) { i++; continue; }
        if (p->rar || eNB->ndlsch[0]) handle_nfapi_dlsch_pdu_NB_IoT(eNB, &proc, &p->pdu, p->sdu);
        if (traza) fprintf(traza, "ev %d npdsch rar=%d rnti=%d rep=%d nsf=%d tbs=%d\n", k, p->rar, p->pdu.ndlsch_pdu.ndlsch_pdu_rel13.rnti, p->pdu.ndlsch_pdu.ndlsch_pdu_rel13.repetition_number, p->pdu.ndlsch_pdu.ndlsch_pdu_rel13.number_of_subframes_for_resource_assignment, p->pdu.ndlsch_pdu.ndlsch_pdu_rel13.length);
        cola[i] = cola[--pendientes];
      }
      phy_procedures_eNB_TX(eNB, &proc, no_relay, NULL, 0, 0);
      if (traza) {
        uint64_t hs = 1469598103934665603ull;
        sumar(&hs, &antenas[0][sf * 14 * n], 14 * n * sizeof(int32_t));
        fprintf(traza, "sf %d %d %d %d %016llx %d\n", info, k, trama, sf, (unsigned long long)hs,
                eNB->ulsch_NB_IoT[0]->harq_process->subcarrier_spacing);
      }
      uint64_t *h = es_sib1(pci, info, trama, sf) ? &h_sib1 : &h_resto;
      sumar(h, &antenas[0][sf * 14 * n], 14 * n * sizeof(int32_t));
      sumar(&h_resto, &eNB->ulsch_NB_IoT[0]->harq_process->subcarrier_spacing, 1);
    }
    fprintf(salida, "huella %d %d %d %d %d %016llx %016llx\n", pci, modo, crs, rel, info,
            (unsigned long long)h_sib1, (unsigned long long)h_resto);
    fflush(salida);
  }
  return 0;
}
