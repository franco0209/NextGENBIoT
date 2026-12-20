/* nextGeNBIot: la bajada NB-IoT de OAI, tal como la llama NB_IoT_TX_procedure, para compararla con nb/phy/dl.
 * Se enlaza con los objetos del eNB (bajada.py). Solo compila en un árbol que aún tenga esa bajada (hasta 0a115ae):
 * con ella se grabaron bajada_huellas.txt. Cada función deja en g el PRB ancla de la subtrama, antes del giro. */
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "PHY/defs.h"
#include "PHY/extern.h"
#include "PHY/LTE_TRANSPORT/defs_NB_IoT.h"
#include "PHY/LTE_TRANSPORT/proto_NB_IoT.h"
#include "PHY/LTE_REFSIG/defs_NB_IoT.h"
#include "PHY/CODING/defs_NB_IoT.h"
#include "UTIL/LOG/log.h"

/* Funciones estáticas de phy_procedures_lte_eNb_NB_IoT.c (bajada.py las copia de la fuente) */
#include "estaticas_tx.inc"

void lte_gold(LTE_DL_FRAME_PARMS *frame_parms, uint32_t lte_gold_table[20][2][14], uint16_t Nid_cell);
void lte_gold_NB_IoT(LTE_DL_FRAME_PARMS *frame_parms, uint32_t lte_gold_table_NB_IoT[20][2][14], uint16_t Nid_cell);
void ccodelte_init_NB_IoT(void);
void ccodelte_init2_NB_IoT(void);
void crcTableInit_NB_IoT(void);
void generate_pilots_NB_IoT(PHY_VARS_eNB *phy_vars_eNB, int32_t **txdataF, int16_t amp, uint16_t Ntti,
                            unsigned short RB_ID, unsigned short With_NSSS);

static PHY_VARS_eNB *eNB;
static int32_t *rejilla;          /* una trama de la antena 0 */
static int32_t *antenas[1];
static NB_IoT_eNB_NDLSCH_t *ndlsch;
static NB_IoT_eNB_NPDCCH_t *npdcch;
static int prb_ancla;

int ref_amp(void) { return AMP; }
int ref_fft(void) { return eNB->frame_parms.ofdm_symbol_size; }
int ref_cp0(void) { return eNB->frame_parms.nb_prefix_samples0; }
int ref_cp(void) { return eNB->frame_parms.nb_prefix_samples; }

void ref_configurar(int pci, int n_rb, int prb)
{
  static int iniciado;
  if (!iniciado) {
    iniciado = 1;
    logInit();
    set_comp_log(PHY, LOG_ERR, LOG_LOW, 1);
    crcTableInit_NB_IoT();
    ccodelte_init_NB_IoT();
    ccodelte_init2_NB_IoT();
    eNB = calloc(1, sizeof *eNB);
    rejilla = calloc(10 * 14 * 2048, sizeof *rejilla);
    antenas[0] = rejilla;
    ndlsch = new_eNB_dlsch_NB_IoT(0, &eNB->frame_parms);
    npdcch = new_eNB_dlcch_NB_IoT(&eNB->frame_parms);
  }
  LTE_DL_FRAME_PARMS *fp = &eNB->frame_parms;
  fp->N_RB_DL = n_rb;
  fp->N_RB_UL = n_rb;
  fp->Ncp = NORMAL;
  fp->Nid_cell = pci;
  fp->nushift = pci % 6;
  fp->nb_antennas_tx = 1;
  fp->nb_antennas_rx = 1;
  fp->nb_antenna_ports_eNB = 1;
  fp->nb_antennas_tx_NB_IoT = 1;
  fp->mode1_flag = 1;
  fp->frame_type = FDD;
  fp->threequarter_fs = 0;
  init_frame_parms(fp, 1);
  lte_gold(fp, eNB->lte_gold_table, pci);
  lte_gold_NB_IoT(fp, eNB->lte_gold_table_NB_IoT, pci);
  prb_ancla = prb;
  memset(&eNB->npbch, 0, sizeof eNB->npbch);
}

/* Solo la subtrama que se mira: sacar() comprueba que nada cae fuera del PRB ancla */
static void limpiar(int sf)
{
  const int n = eNB->frame_parms.ofdm_symbol_size;
  memset(&rejilla[sf * 14 * n], 0, 14 * n * sizeof *rejilla);
}

static int inicio(void)
{
  const LTE_DL_FRAME_PARMS *fp = &eNB->frame_parms;
  const int n = fp->ofdm_symbol_size, mitad = (fp->N_RB_DL + 1) / 2, impar = fp->N_RB_DL % 2;
  return prb_ancla < fp->N_RB_DL / 2 ? n - 12 * (fp->N_RB_DL / 2) - 6 * impar + 12 * (prb_ancla % mitad)
                                     : 1 + 6 * impar + 12 * (prb_ancla % mitad);
}

static void sacar(int sf, int16_t g[14][12][2])
{
  const int n = eNB->frame_parms.ofdm_symbol_size, k0 = inicio();
  for (int l = 0; l < 14; l++)
    memcpy(g[l], &rejilla[(sf * 14 + l) * n + k0], 12 * sizeof(int32_t));
  /* Nada fuera del PRB ancla */
  for (int l = 0; l < 14; l++)
    for (int k = 0; k < n; k++)
      if ((k < k0 || k >= k0 + 12) && rejilla[(sf * 14 + l) * n + k]) abort();
}

void ref_npss(int16_t g[14][12][2])
{
  limpiar(5);
  generate_npss_NB_IoT(antenas, AMP, &eNB->frame_parms, 3, 10, prb_ancla);
  sacar(5, g);
}

void ref_nsss(int16_t g[14][12][2], int trama)
{
  limpiar(9);
  generate_sss_NB_IoT(antenas, AMP, &eNB->frame_parms, 3, 18, trama, prb_ancla);
  sacar(9, g);
}

void ref_nrs(int16_t g[14][12][2], int sf, int con_nsss)
{
  limpiar(sf);
  generate_pilots_NB_IoT(eNB, antenas, AMP, sf, prb_ancla, con_nsss);
  sacar(sf, g);
}

void ref_crs(int16_t g[14][12][2], int sf, int con_nsss)
{
  limpiar(sf);
  generate_lte_crs_prb_NB_IoT(eNB, antenas, AMP, sf, prb_ancla, con_nsss);
  sacar(sf, g);
}

void ref_npbch(int16_t g[14][12][2], const uint8_t mib[5], int trama, int rel13_5)
{
  uint8_t pdu[5];
  memcpy(pdu, mib, 5);
  limpiar(0);
  generate_npbch(&eNB->npbch, antenas, AMP, &eNB->frame_parms, pdu, trama % 64, prb_ancla, rel13_5);
  sacar(0, g);
}

void ref_codificar_npdsch(const uint8_t *tb, int bytes, int nsf, int G, uint8_t *e)
{
  uint8_t copia[256];
  memcpy(copia, tb, bytes);
  ndlsch->harq_process->TBS = 8 * bytes;
  dlsch_encoding_NB_IoT(copia, ndlsch, nsf, G);
  memcpy(e, ndlsch->harq_process->e, nsf * G);
}

void ref_aleatorizar_npdsch(int n, int trama, int sf, int rnti, int rel13_5, int sib, uint8_t *s)
{
  dlsch_scrambling_Gen_NB_IoT(&eNB->frame_parms, ndlsch, n, trama, 2 * sf, rnti, rel13_5, sib);
  memcpy(s, ndlsch->harq_process->s_e, n);
}

void ref_mapear_npdsch(int16_t g[14][12][2], const uint8_t *s, int G, int ctrl, int sf)
{
  memcpy(ndlsch->harq_process->s_e, s, G);
  limpiar(sf);
  dlsch_modulation_NB_IoT(antenas, AMP, &eNB->frame_parms, ctrl, ndlsch, G, 0, sf, prb_ancla);
  sacar(sf, g);
}

void ref_codificar_dci(const uint8_t *dci, int A, uint16_t rnti, int G, uint8_t *e)
{
  uint8_t copia[8];
  memcpy(copia, dci, (A + 7) / 8);
  npdcch->rnti[0] = rnti;
  dci_encoding_NB_IoT(copia, npdcch, A, G, 0, 2);
  memcpy(e, npdcch->npdcch_e[0], G);
}

void ref_aleatorizar_dci(int G, int sf, uint8_t *e)
{
  memcpy(npdcch->npdcch_e[0], e, G);
  npdcch_scrambling_NB_IoT(&eNB->frame_parms, npdcch, G, 2 * sf, 0, 2);
  memcpy(e, npdcch->npdcch_e[0], G);
}

void ref_mapear_dci(int16_t g[14][12][2], const uint8_t *e, int G, int ctrl, int sf)
{
  memcpy(npdcch->npdcch_e[0], e, G);
  limpiar(sf);
  dci_modulation_NB_IoT(antenas, AMP, &eNB->frame_parms, ctrl, npdcch, 0, 2, 0, sf, prb_ancla);
  sacar(sf, g);
}

void ref_colocar(int16_t g[14][12][2], int sf, int escala, int32_t *lte)
{
  const int n = eNB->frame_parms.ofdm_symbol_size, k0 = inicio();
  limpiar(sf);
  for (int l = 0; l < 14; l++)
    memcpy(&rejilla[(sf * 14 + l) * n + k0], g[l], 12 * sizeof(int32_t));
  nbiot_inband_rotation(antenas, &eNB->frame_parms, sf, prb_ancla, escala);
  memcpy(lte, &rejilla[sf * 14 * n], 14 * n * sizeof(int32_t));
}
