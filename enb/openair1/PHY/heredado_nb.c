/* nextGeNBIot: envoltorio del receptor NPUSCH heredado (heredado_nb.h). Le prepara solo lo que usa. */
#include <stdlib.h>
#include <string.h>
#include "PHY/defs.h"
#include "PHY/defs_NB_IoT.h"
#include "PHY/extern.h"
#include "PHY/CODING/defs.h"
#include "PHY/CODING/vars.h"   /* tablas del entrelazador turbo */
#include "PHY/LTE_REFSIG/defs_NB_IoT.h"
#include "PHY/LTE_TRANSPORT/proto_NB_IoT.h"
#include "PHY/heredado_nb.h"
#include "assertions.h"
#include "nb_config.h"

enum { MUESTRAS = 7680, PRB = 25, FFT = 512, SIMBOLOS = 14, ANCLA = 22 };

static PHY_VARS_eNB *enb;
static int veredicto[2];   /* de la subtrama: datos y ACK. 0 nada, 1 bien, 2 mal */

static int32_t **una_antena(size_t muestras)
{
  int32_t **a = malloc(sizeof *a);
  AssertFatal(a && posix_memalign((void **)a, 32, muestras * sizeof(int32_t)) == 0, "sin memoria\n");
  memset(*a, 0, muestras * sizeof(int32_t));
  return a;
}

void heredado_iniciar(int pci)
{
  if (enb) return;
  void *memoria;
  AssertFatal(posix_memalign(&memoria, 32, sizeof *enb) == 0, "sin memoria\n");
  enb = memset(memoria, 0, sizeof *enb);

  LTE_DL_FRAME_PARMS *fp = &enb->frame_parms;
  fp->N_RB_DL = fp->N_RB_UL = PRB;
  fp->Nid_cell = pci;
  fp->nb_antennas_rx = fp->nb_antennas_tx = 1;
  fp->symbols_per_tti = SIMBOLOS;
  fp->samples_per_tti = MUESTRAS;
  fp->ofdm_symbol_size = FFT;
  fp->first_carrier_offset = FFT - PRB * 6;
  fp->subcarrier_spacing = 1;

  enb->common_vars.rxdata[0] = una_antena(10 * MUESTRAS);
  enb->common_vars.rxdataF[0] = una_antena(FFT * SIMBOLOS);
  LTE_eNB_PUSCH *p = calloc(1, sizeof *p);
  AssertFatal(p, "sin memoria\n");
  p->rxdataF_ext[0] = una_antena(2 * PRB * 12 * SIMBOLOS);
  p->rxdataF_comp[0] = una_antena(PRB * 12 * SIMBOLOS);
  p->drs_ch_estimates[0] = una_antena(PRB * 12 * SIMBOLOS);
  p->llr = (int16_t *)*una_antena((8 * (3 * 8 * 6144 + 12)) / 2);
  enb->pusch_vars[0] = p;
  enb->ulsch_NB_IoT[0] = new_eNB_ulsch_NB_IoT(MAX_TURBO_ITERATIONS, PRB, 0);
  AssertFatal(enb->ulsch_NB_IoT[0], "sin memoria\n");

  crcTableInit();
  init_td16();
  generate_ul_ref_sigs_rx_NB_IoT();
}

int heredado_listo(void)
{
  heredado_iniciar(nb_config()->Nid_cell);
  return 1;
}

void heredado_empezar(int formato, int msg3, int mcs, int i_ru, int i_rep, int tono, int rv, int rnti, int tbs_bytes)
{
  NB_IoT_eNB_NULSCH_t *u = enb->ulsch_NB_IoT[0];
  NB_IoT_UL_eNB_HARQ_t *h = u->harq_process;
  u->Msg3_active = 1;
  u->Msg3_flag = msg3;
  u->flag_vars = 1;
  u->rnti = rnti;
  u->npusch_format = formato == 1 ? 0 : 1;
  h->subcarrier_spacing = 1;
  h->subcarrier_indication = tono;
  h->resource_assignment = i_ru;
  h->mcs = mcs;
  h->rvidx = rv;
  h->repetition_number = i_rep;
  h->TBS = tbs_bytes;
  veredicto[0] = veredicto[1] = 0;
}

void heredado_subtrama(const int16_t *iq, int trama, int sf)
{
  veredicto[0] = veredicto[1] = 0;
  memcpy(&enb->common_vars.rxdata[0][0][sf * MUESTRAS], iq, MUESTRAS * 4);
  rx_ulsch_Gen_NB_IoT(enb, NULL, 0, 0, ANCLA, sf, trama);
}

void heredado_veredicto(int formato, int bien) { veredicto[formato != 0] = bien ? 1 : 2; }

int heredado_activo(void) { return enb->ulsch_NB_IoT[0]->Msg3_active; }

int heredado_resultado(int formato, uint8_t *bytes, int n)
{
  if (formato == 2) return veredicto[1];
  if (veredicto[0] != 1) return 0;
  memcpy(bytes, enb->ulsch_NB_IoT[0]->harq_process->b, n);
  return 1;
}
