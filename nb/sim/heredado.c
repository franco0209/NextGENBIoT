/* nextGeNBIot: acceso al receptor NPUSCH heredado (rx_ulsch_Gen_NB_IoT) desde el banco de subida. Se carga dentro de
 * lte-softmodem, así que usa las estructuras que el propio eNB inicializa. Rellena lo mismo que
 * schedule_response_NB_IoT (IF_Module_L1_primitives_NB_IoT.c) con una concesión. */
#include <string.h>
#include "PHY/defs_NB_IoT.h"
#include "PHY/extern.h"
#include "PHY/extern_NB_IoT.h"
#include "PHY/LTE_TRANSPORT/proto_NB_IoT.h"
#include "SCHED/defs_NB_IoT.h"
#include "nb_ajustes.h"

extern int nbiot_nprach_period_ms, nbiot_nprach_start_ms;

static PHY_VARS_eNB *enb(void) { return PHY_vars_eNB_g[0][0]; }

int heredado_listo(void)
{
  PHY_VARS_eNB *e = enb();
  /* el receptor se salta las 12 subtramas de cada ventana NPRACH: se lleva la ventana fuera de las que usa el banco */
  nbiot_nprach_period_ms = 10240;
  nbiot_nprach_start_ms = 10228;
#ifdef NB_NUCLEO
  nb_ajustes_vigentes.ul_receptor = 0;   /* aquí se mide el heredado */
#endif
  return e && e->ulsch_NB_IoT[0] && e->pusch_vars[0] && e->common_vars.rxdata[0][0] && e->UL_INFO.RX_NPUSCH.rx_pdu_list;
}

void heredado_empezar(int formato, int msg3, int mcs, int i_ru, int i_rep, int tono, int rv, int rnti, int tbs_bytes)
{
  NB_IoT_eNB_NULSCH_t *u = enb()->ulsch_NB_IoT[0];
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
  enb()->UL_INFO.RX_NPUSCH.number_of_pdus = 0;
  enb()->UL_INFO.nb_harq_ind.nb_harq_indication_body.number_of_harqs = 0;
}

void heredado_subtrama(const int16_t *iq, int trama, int sf)
{
  PHY_VARS_eNB *e = enb();
  eNB_rxtx_proc_t *p = &e->proc.proc_rxtx[0];
  p->frame_rx = trama;
  p->subframe_rx = sf;
  memcpy(&e->common_vars.rxdata[0][0][sf * 7680], iq, 7680 * 4);
  rx_ulsch_Gen_NB_IoT(e, p, 0, 0, 22, sf, trama);
}

/* 1 = bloque recibido (o ACK), 2 = NACK, 0 = nada; copia el bloque en bytes */
int heredado_resultado(int formato, uint8_t *bytes, int n)
{
  PHY_VARS_eNB *e = enb();
  if (formato == 1) {
    if (e->UL_INFO.RX_NPUSCH.number_of_pdus != 1) return 0;
    memcpy(bytes, e->ulsch_NB_IoT[0]->harq_process->b, n);
    return 1;
  }
  if (e->UL_INFO.nb_harq_ind.nb_harq_indication_body.number_of_harqs != 1) return 0;
  return e->UL_INFO.nb_harq_ind.nb_harq_indication_body.nb_harq_pdu_list[0].nb_harq_indication_fdd_rel13.harq_tb1;
}
