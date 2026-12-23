/* nextGeNBIot: une el MAC propio (nb/mac) con el resto del eNB. La capa física llama a UL_indication_NB_IoT en cada
 * subtrama con lo recibido, y aquí se le devuelve qué emitir y qué escuchar (Sched_Rsp). Solo lo usa el hilo de radio. */
#include <string.h>
#include "nb_mac.h"
#include "nb_ajustes.h"
#include "mac_nb.h"
#include "openair2/PHY_INTERFACE/IF_Module_NB_IoT.h"
#include "openair2/RRC/LITE/proto_NB_IoT.h"
#include "LAYER2/RLC/rlc.h"
#include "LAYER2/PDCP_v10.1.0/pdcp.h"
#include "RRC/L2_INTERFACE/openair_rrc_L2_interface.h"
#include "UTIL/LOG/log.h"
#include "assertions.h"
#include "intertask_interface.h"

#define VUELTA (1024 * 1024 * 10)   /* subtramas en las 1024 hipertramas */
#define SRB1BIS 3

extern unsigned char NB_eNB_INST;  /* lo nombra PROTOCOL_CTXT_SET_BY_MODULE_ID */
extern int nbiot_nprach_sfn;        /* PHY: trama en que empezó el último preámbulo */

/* Lo que se entrega a la PHY en una subtrama. Lo lee antes de volver de schedule_response_NB_IoT */
static struct {
  nfapi_tx_request_t tx;           nfapi_tx_request_pdu_t tx_pdu[2];
  nfapi_ul_config_request_t ul;    nfapi_ul_config_request_pdu_t ul_pdu[NB_MAC_SUBIDAS];
  nfapi_hi_dci0_request_t dci0;    nfapi_hi_dci0_request_pdu_t dci0_pdu;
  nfapi_dl_config_request_t dl;    nfapi_dl_config_request_pdu_t dl_pdu;
} resp;
static struct { frame_t trama; sub_frame_t sf; } ahora;

static int rlc_pendiente(uint16_t rnti, int cabe)
{
  return mac_rlc_status_ind(0, rnti, 0, ahora.trama, ahora.sf, 1, 0, SRB1BIS, cabe).bytes_in_buffer;
}
static int rlc_saca(uint16_t rnti, int cabe, uint8_t *pdu)
{
  return mac_rlc_data_req(0, rnti, 0, ahora.trama, 1, 0, SRB1BIS, cabe, (char *)pdu);
}
static void rlc_llega(uint16_t rnti, int lcid, const uint8_t *pdu, int n)
{
  mac_rlc_data_ind(0, rnti, 0, ahora.trama, 1, 0, lcid, (char *)pdu, n, 1, NULL);
}
static const uint8_t *msg3(uint16_t rnti, const uint8_t *ccch, int n)
{
  mac_rrc_data_ind(0, 0, ahora.trama, ahora.sf, rnti, CCCH, ccch, n, 1, 0, 0);
  return mac_rrc_msg3_ind_NB_IoT((uint8_t *)ccch, rnti, n);
}
static void perdido(uint16_t rnti)
{
  MessageDef *m = itti_alloc_new_message(TASK_MAC_ENB, RRC_MAC_UE_PERDIDO);
  RRC_MAC_UE_PERDIDO(m).rnti = rnti;
  itti_send_msg_to_task(TASK_RRC_ENB, 0, m);
}
static void registro(const char *linea) { LOG_I(MAC, "%s\n", linea); }

void mac_nb_iniciar(const nb_mac_config_t *c)
{
  static const nb_mac_entorno_t entorno = {rlc_pendiente, rlc_saca, rlc_llega, msg3, perdido, registro};
  nb_mac_iniciar(c, &entorno);
}

/* Capa 2: memoria, RLC y PDCP */
void mac_nb_l2_iniciar(void)
{
  AssertFatal(rlc_module_init() == 0, "no arranca RLC\n");
  rrc_rlc_register_rrc(rrc_data_ind, NULL);
  pdcp_layer_init();
}

static nfapi_dl_config_request_pdu_t *una_pdu(int tipo, int tamano, const uint8_t *datos)
{
  resp.dl.dl_config_request_body.number_pdu = 1;
  resp.dl_pdu.pdu_type = tipo;
  resp.dl_pdu.pdu_size = 2 + tamano;
  resp.tx_pdu[1].segments[0].segment_data = (uint8_t *)datos;
  return &resp.dl_pdu;
}

static void bajada(const nb_mac_bajada_t *b, int hsfn)
{
  static const int n_sf[8] = {1, 2, 3, 4, 5, 6, 8, 10};
  uint8_t n = 0;

  switch (b->que) {
  case NB_MAC_MIB: {
    const uint8_t *mib = get_NB_IoT_MIB(0, ahora.trama, hsfn, &n);
    nfapi_dl_config_nbch_pdu_rel13_t *p = &una_pdu(NFAPI_DL_CONFIG_NBCH_PDU_TYPE, sizeof *p, mib)->nbch_pdu.nbch_pdu_rel13;
    p->length = n;
    p->pdu_index = 1;
    p->transmission_power = 6000;
    break;
  }
  case NB_MAC_SIB1: {
    const uint8_t *sib1 = get_NB_IoT_SIB1(0, 0, hsfn, &n);
    nfapi_dl_config_ndlsch_pdu_rel13_t *p = &una_pdu(NFAPI_DL_CONFIG_NDLSCH_PDU_TYPE, sizeof *p, sib1)->ndlsch_pdu.ndlsch_pdu_rel13;
    p->length = n;
    p->pdu_index = 1;
    p->rnti = SI_RNTI;
    p->modulation = 2;
    p->repetition_number = 10;
    p->number_of_subframes_for_resource_assignment = 8;
    break;
  }
  case NB_MAC_DATOS: {
    nfapi_dl_config_ndlsch_pdu_rel13_t *p = &una_pdu(NFAPI_DL_CONFIG_NDLSCH_PDU_TYPE, sizeof *p, b->pdu)->ndlsch_pdu.ndlsch_pdu_rel13;
    p->length = b->bits;
    p->pdu_index = 1;
    p->rnti_type = b->rnti_tipo;
    p->rnti = b->rnti;
    p->resource_assignment = b->dci.recurso;
    p->repetition_number = b->dci.rep;
    p->modulation = 2;
    p->number_of_subframes_for_resource_assignment = b->rnti == SI_RNTI ? b->dci.recurso : n_sf[b->dci.recurso & 7];
    break;
  }
  case NB_MAC_DCI_N1: {
    nfapi_dl_config_npdcch_pdu_rel13_t *p = &una_pdu(NFAPI_DL_CONFIG_NPDCCH_PDU_TYPE, sizeof *p, NULL)->npdcch_pdu.npdcch_pdu_rel13;
    resp.dl.dl_config_request_body.number_dci = 1;
    p->pdu_index = 1;
    p->aggregation_level = 1;
    p->rnti_type = b->rnti_tipo;
    p->rnti = b->rnti;
    p->scheduling_delay = b->dci.retardo;
    p->resource_assignment = b->dci.recurso;
    p->repetition_number = b->dci.rep;
    p->mcs = b->dci.mcs;
    p->new_data_indicator = b->dci.ndi;
    p->harq_ack_resource = b->dci.ack;
    p->dci_subframe_repetition_number = b->dci.dci_rep;
    p->desde_k0 = b->desde_k0;
    break;
  }
  case NB_MAC_DCI_N0: {
    nfapi_hi_dci0_npdcch_dci_pdu_rel13_t *p = &resp.dci0_pdu.npdcch_dci_pdu.npdcch_dci_pdu_rel13;
    resp.dci0.hi_dci0_request_body.number_of_dci = 1;
    resp.dci0_pdu.pdu_type = NFAPI_HI_DCI0_NPDCCH_DCI_PDU_TYPE;
    resp.dci0_pdu.pdu_size = 2 + sizeof *p;
    p->aggregation_level = 1;
    p->rnti = b->rnti;
    p->subcarrier_indication = b->dci.tono;
    p->resource_assignment = b->dci.recurso;
    p->scheduling_delay = b->dci.retardo;
    p->mcs = b->dci.mcs;
    p->repetition_number = b->dci.rep;
    p->new_data_indicator = b->dci.ndi;
    p->dci_subframe_repetition_number = b->dci.dci_rep;
    p->desde_k0 = b->desde_k0;
    p->rmax = b->rmax;
    break;
  }
  }
}

static void subida(const nb_mac_subida_t *s)
{
  nfapi_ul_config_request_pdu_t *q = &resp.ul_pdu[resp.ul.ul_config_request_body.number_of_pdus++];
  nfapi_ul_config_nulsch_pdu_rel13_t *p = &q->nulsch_pdu.nulsch_pdu_rel13;
  q->pdu_type = NFAPI_UL_CONFIG_NULSCH_PDU_TYPE;
  q->pdu_size = 2 + sizeof *p;
  p->rnti = s->rnti;
  p->nulsch_format = s->ack;
  if (s->ack) {
    p->size = 16;
    p->nb_harq_information.nb_harq_information_rel13_fdd.harq_ack_resource = s->dci.ack;
  } else {
    p->size = s->bytes;
    p->subcarrier_indication = s->dci.tono;
    p->resource_assignment = s->dci.recurso;
    p->mcs = s->dci.mcs;
    p->repetition_number = s->dci.rep;
    p->new_data_indication = s->dci.ndi;
  }
}

/* Msg1 y Msg3 inyectados para probar el acceso sin radio (docs/configuracion.md) */
static void ganchos(uint32_t sf)
{
  static int msg1, msg3_hecho;
  const nb_ajustes_t *a = nb_ajustes();
  if (!nb_mac_toca_comun()) return;
  if ((a->fake_msg1_def && !msg1 && (int)sf >= a->fake_msg1) || (a->fake_msg1b_def && msg1 == 1 && (int)sf >= a->fake_msg1b)) {
    const int sfn = sf / 10 % 1024;
    msg1++;
    nb_mac_preambulo(5, 0, nbiot_nprach_sfn >= 0 ? nbiot_nprach_sfn : sfn, 0);
    printf("FAKE_MSG1 injected at subframe %u sfn %d preamble 5 ra_rnti %d\n", sf, sfn, (sfn >> 2) + 1);
  } else if (a->fake_msg3 && !msg3_hecho && nb_mac_espera_msg3()) {
    static const uint8_t pdu[11] = {0x00, 0x3a, 0x22, 0x24, 0x68, 0xac, 0xf1, 0x34, 0x40, 0x00, 0x00};
    msg3_hecho = 1;
    printf("FAKE_MSG3 injected at subframe %u\n", sf);
    nb_mac_bloque(0x0101, pdu, sizeof pdu);
  }
}

/* La llama la capa física en cada subtrama: entra lo recibido en ella y sale lo que hay que hacer cuatro después */
void UL_indication_NB_IoT(UL_IND_NB_IoT_t *u)
{
  const uint32_t sf = (u->hypersfn * 10240 + u->frame * 10 + u->subframe + 4) % VUELTA;
  ahora.trama = u->frame;
  ahora.sf = u->subframe;
  nb_mac_abrir(sf);
  static uint32_t anterior;
  if (sf < anterior) LOG_I(MAC, "vuelta de la hipertrama\n");
  anterior = sf;

  for (int i = 0; i < u->nrach_ind.number_of_initial_scs_detected; i++) {
    const nfapi_nrach_indication_pdu_rel13_t *p = &u->nrach_ind.nrach_pdu_list[i].nrach_indication_rel13;
    nb_mac_preambulo(p->initial_sc, p->nrach_ce_level, nbiot_nprach_sfn >= 0 ? nbiot_nprach_sfn : u->frame, p->timing_advance);
    nb_mac_acceso_en_curso();
  }
  if (u->nb_harq_ind.nb_harq_indication_body.number_of_harqs > 0) {
    const nfapi_nb_harq_indication_pdu_t *p = &u->nb_harq_ind.nb_harq_indication_body.nb_harq_pdu_list[0];
    nb_mac_ack(p->rx_ue_information.rnti, p->nb_harq_indication_fdd_rel13.harq_tb1 == 1 || nb_ajustes()->fake_msg3);
  }
  for (int i = 0; i < u->RX_NPUSCH.number_of_pdus; i++) {
    const nfapi_rx_indication_pdu_t *p = &u->RX_NPUSCH.rx_pdu_list[i];
    nb_mac_bloque(p->rx_ue_information.rnti, p->data, p->rx_indication_rel8.length);
  }
  u->nrach_ind.number_of_initial_scs_detected = 0;
  u->nb_harq_ind.nb_harq_indication_body.number_of_harqs = 0;
  u->RX_NPUSCH.number_of_pdus = 0;
  ganchos(sf);

  protocol_ctxt_t ctxt;
  PROTOCOL_CTXT_SET_BY_MODULE_ID(&ctxt, 0, ENB_FLAG_YES, NOT_A_RNTI, sf / 10 % 1024, sf % 10, 0);
  pdcp_run(&ctxt);

  const nb_mac_orden_t *o = nb_mac_cerrar();
  const int hsfn = sf / 10240;
  ahora.trama = sf / 10 % 1024;
  ahora.sf = sf % 10;
  /* A cero: la PHY lee campos que aquí no se rellenan */
  memset(&resp, 0, sizeof resp);
  resp.tx.tx_request_body.tx_pdu_list = resp.tx_pdu;
  resp.ul.ul_config_request_body.ul_config_pdu_list = resp.ul_pdu;
  resp.dci0.hi_dci0_request_body.hi_dci0_pdu_list = &resp.dci0_pdu;
  resp.dl.dl_config_request_body.dl_config_pdu_list = &resp.dl_pdu;
  bajada(&o->bajada, hsfn);
  for (int i = 0; i < o->n_subidas; i++) subida(&o->subida[i]);
  Sched_Rsp_NB_IoT_t rsp = {.hypersfn = hsfn, .frame = ahora.trama, .subframe = ahora.sf, .DL_req = &resp.dl,
                            .UL_req = &resp.ul, .HI_DCI0_req = &resp.dci0, .TX_req = &resp.tx};
  schedule_response_NB_IoT(&rsp);
}
