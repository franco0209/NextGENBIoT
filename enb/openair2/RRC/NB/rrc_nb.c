/* nextGeNBIot (2026): tarea RRC del eNB NB-IoT. Pasa los mensajes de las colas (ITTI) al núcleo (nb/rrc) y hace lo que este
 * pide: RLC, PDCP, MAC, S1AP y GTP-U. Un solo eNB (instancia 0) y solo CP-CIoT.
 *
 * El Msg4 no pasa por el núcleo: el MAC lo necesita en el acto, en su hilo, y es igual para todos los módems. Se codifica una
 * vez al arrancar. */
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "rrc_nb.h"
#include "codec_nb.h"
#include "nb_rrc.h"
#include "nb_ajustes.h"
#include "assertions.h"
#include "intertask_interface.h"
#include "UTIL/LOG/log.h"
#include "UTIL/OCG/OCG.h"
#include "UTIL/OCG/OCG_extern.h"
#include "RRC/LITE/defs.h"
#include "RRC/L2_INTERFACE/openair_rrc_L2_interface.h"
#include "MESSAGES/asn1_msg_NB_IoT.h"
#include "LAYER2/RLC/rlc.h"
#include "LAYER2/PDCP_v10.1.0/pdcp.h"
#include "nb_config.h"
#include "gtpv1u_eNB_task.h"
#include "nb_mac.h"

enum { INSTANCIA = 0, SRB1BIS = 3 };
extern int nbiot_rlc_reset;      /* RLC: reiniciar las entidades que ya existan al configurarlas */

static uint8_t msg4[256];        /* RRCConnectionSetup-NB; ceros detrás */

/* ---------------------------------------------------------------- lo que pide el núcleo */
static protocol_ctxt_t contexto(uint16_t rnti)
{
  protocol_ctxt_t c;
  memset(&c, 0, sizeof(c));
  c.module_id = c.instance = c.eNB_index = INSTANCIA;
  c.enb_flag = ENB_FLAG_YES;
  c.rnti = rnti;
  return c;
}

static nas_pdu_t copia(nb_rrc_nas_t nas)
{
  nas_pdu_t c = {.buffer = malloc(nas.n ? nas.n : 1), .length = nas.n};
  AssertFatal(c.buffer != NULL, "sin memoria para un NAS de %u bytes\n", nas.n);
  if (nas.n) memcpy(c.buffer, nas.p, nas.n);
  return c;
}

/* SRB1 y SRB1bis (rlc_rrc.c crea los dos con los mismos valores) con los srb1_parameters del .conf */
static void abrir_srb(uint16_t rnti)
{
  const nb_config_t *k = nb_config();
  struct SRB_ToAddMod__rlc_Config rlc = {.present = SRB_ToAddMod__rlc_Config_PR_explicitValue};
  rlc.choice.explicitValue.present = RLC_Config_PR_am;
  struct RLC_Config__am *am = &rlc.choice.explicitValue.choice.am;
  /* O26: sondeo de al menos 500 ms. Con los 80 ms de LTE la retransmisión salta antes de que el módem pueda mandar su
     estado y la conexión muere */
  am->ul_AM_RLC.t_PollRetransmit = k->srb1.t_poll_retransmit < T_PollRetransmit_ms500 ? T_PollRetransmit_ms500
                                                                                    : k->srb1.t_poll_retransmit;
  am->ul_AM_RLC.pollPDU = k->srb1.poll_pdu;
  am->ul_AM_RLC.pollByte = k->srb1.poll_byte;
  am->ul_AM_RLC.maxRetxThreshold = k->srb1.max_retx_threshold;
  am->dl_AM_RLC.t_Reordering = k->srb1.t_reordering;
  am->dl_AM_RLC.t_StatusProhibit = k->srb1.t_status_prohibit;

  SRB_ToAddMod_t srb = {.srb_Identity = 1, .rlc_Config = &rlc};
  SRB_ToAddMod_t *uno[1] = {&srb};
  SRB_ToAddModList_t lista;
  memset(&lista, 0, sizeof(lista));
  lista.list.array = uno;
  lista.list.count = lista.list.size = 1;

  protocol_ctxt_t c = contexto(rnti);
  nbiot_rlc_reset = 1;
  rrc_rlc_config_asn1_req(&c, &lista, NULL, NULL, NULL);
  nbiot_rlc_reset = 0;
}

/* Por SRB1bis, con PDCP transparente */
static void a_pdcp(uint16_t rnti, const uint8_t *sdu, size_t n)
{
  static mui_t mui;
  uint8_t *b = itti_malloc(TASK_RRC_ENB, TASK_PDCP_ENB, n);
  memcpy(b, sdu, n);
  MessageDef *m = itti_alloc_new_message(TASK_RRC_ENB, RRC_DCCH_DATA_REQ);
  memset(&RRC_DCCH_DATA_REQ(m), 0, sizeof(RRC_DCCH_DATA_REQ(m)));
  RRC_DCCH_DATA_REQ(m).enb_flag = ENB_FLAG_YES;
  RRC_DCCH_DATA_REQ(m).rb_id = SRB1BIS;
  RRC_DCCH_DATA_REQ(m).muip = mui++;
  RRC_DCCH_DATA_REQ(m).confirmp = SDU_CONFIRM_NO;
  RRC_DCCH_DATA_REQ(m).sdu_size = n;
  RRC_DCCH_DATA_REQ(m).sdu_p = b;
  RRC_DCCH_DATA_REQ(m).mode = PDCP_TRANSMISSION_MODE_TRANSPARENT;
  RRC_DCCH_DATA_REQ(m).rnti = rnti;
  itti_send_msg_to_task(TASK_PDCP_ENB, INSTANCIA, m);
}

static int enviar_nas(uint16_t rnti, uint8_t tx, nb_rrc_nas_t nas)
{
  uint8_t sdu[NB_RRC_SDU_MAX];
  const size_t n = nb_codec_dl_nas(sdu, sizeof(sdu), tx, nas);
  if (!n) return -1;
  LOG_I(RRC, "UE %x: NAS de bajada (%u bytes) por SRB1bis\n", rnti, nas.n);
  a_pdcp(rnti, sdu, n);
  return 0;
}

static void enviar_liberacion(uint16_t rnti, uint8_t tx)
{
  uint8_t sdu[32];
  const size_t n = nb_codec_liberacion(sdu, sizeof(sdu), tx);
  AssertFatal(n > 0, "RRCConnectionRelease-NB sin codificar\n"); /* es fijo: nada de fuera lo cambia */
  LOG_I(RRC, "UE %x: RRCConnectionRelease-NB\n", rnti);
  a_pdcp(rnti, sdu, n);
  nb_mac_liberar(rnti); /* después de encolarlo (O29) */
}

/* O41: S1AP numera las causas de otra forma (TS 36.413 9.2.1.3a). La gramática S1AP R10.5 no tiene mo-ExceptionData: va como
   datos, igual que los valores reservados */
static rrc_establishment_cause_t causa_s1ap(uint8_t causa)
{
  switch (causa) {
  case NB_RRC_CAUSA_MT_ACCESS:      return RRC_CAUSE_MT_ACCESS;
  case NB_RRC_CAUSA_MO_SIGNALLING:  return RRC_CAUSE_MO_SIGNALLING;
  case NB_RRC_CAUSA_DELAY_TOLERANT: return RRC_CAUSE_DELAY_TOLERANT_ACCESS;
  default:                          return RRC_CAUSE_MO_DATA;
  }
}

static void s1_inicial(const nb_rrc_inicial_t *i)
{
  MessageDef *m = itti_alloc_new_message(TASK_RRC_ENB, S1AP_NAS_FIRST_REQ);
  s1ap_nas_first_req_t *q = &S1AP_NAS_FIRST_REQ(m);
  memset(q, 0, sizeof(*q));
  q->eNB_ue_s1ap_id = i->s1;
  q->establishment_cause = causa_s1ap(i->causa);
  q->nas_pdu = copia(i->nas); /* lo libera S1AP */
  if (i->identidad.tipo == NB_RRC_ID_S_TMSI) {
    q->ue_identity.presenceMask |= UE_IDENTITIES_s_tmsi;
    q->ue_identity.s_tmsi.mme_code = i->identidad.mmec;
    q->ue_identity.s_tmsi.m_tmsi = i->identidad.m_tmsi;
  }
  if (i->mme.hay) {
    const nb_config_t *p = nb_config();
    q->ue_identity.presenceMask |= UE_IDENTITIES_gummei;
    q->ue_identity.gummei.mcc = i->mme.hay_mcc ? i->mme.mcc : p->mcc;
    q->ue_identity.gummei.mnc = i->mme.hay_mnc ? i->mme.mnc : p->mnc;
    q->ue_identity.gummei.mnc_len = i->mme.hay_mnc ? i->mme.mnc_cifras : p->mnc_cifras;
    q->ue_identity.gummei.mme_group_id = i->mme.grupo;
    q->ue_identity.gummei.mme_code = i->mme.mmec;
  }
  LOG_I(RRC, "UE %x: conectado; causa %d, %s, NAS de %u bytes\n", i->rnti, i->causa,
        i->identidad.tipo == NB_RRC_ID_S_TMSI ? "S-TMSI" : "identidad aleatoria", i->nas.n);
  itti_send_msg_to_task(TASK_S1AP, INSTANCIA, m);
}

static void s1_nas(uint32_t s1, nb_rrc_nas_t nas)
{
  MessageDef *m = itti_alloc_new_message(TASK_RRC_ENB, S1AP_UPLINK_NAS);
  S1AP_UPLINK_NAS(m).eNB_ue_s1ap_id = s1;
  S1AP_UPLINK_NAS(m).nas_pdu = copia(nas); /* lo libera S1AP */
  itti_send_msg_to_task(TASK_S1AP, INSTANCIA, m);
}

static void s1_nas_no_entregado(uint32_t s1, nb_rrc_nas_t nas)
{
  MessageDef *m = itti_alloc_new_message(TASK_RRC_ENB, S1AP_NAS_NON_DELIVERY_IND);
  LOG_W(RRC, "NAS de bajada para una conexion que no existe (eNB-UE-S1AP-ID %u)\n", s1);
  S1AP_NAS_NON_DELIVERY_IND(m).eNB_ue_s1ap_id = s1;
  S1AP_NAS_NON_DELIVERY_IND(m).nas_pdu = copia(nas); /* lo libera S1AP */
  itti_send_msg_to_task(TASK_S1AP, INSTANCIA, m);
}

static void s1_contexto_hecho(uint32_t s1, const nb_rrc_portador_t *p, int n)
{
  MessageDef *m = itti_alloc_new_message(TASK_RRC_ENB, S1AP_INITIAL_CONTEXT_SETUP_RESP);
  s1ap_initial_context_setup_resp_t *r = &S1AP_INITIAL_CONTEXT_SETUP_RESP(m);
  memset(r, 0, sizeof(*r));
  r->eNB_ue_s1ap_id = s1;
  r->nb_of_e_rabs = n;
  for (int k = 0; k < n; k++) {
    r->e_rabs[k].e_rab_id = p[k].id;
    r->e_rabs[k].gtp_teid = p[k].teid;
    r->e_rabs[k].eNB_addr.length = 4; /* bytes: así lo espera s1ap_eNB_initial_ctxt_resp */
    memcpy(r->e_rabs[k].eNB_addr.buffer, p[k].dir.dir, sizeof(r->e_rabs[k].eNB_addr.buffer));
  }
  itti_send_msg_to_task(TASK_S1AP, INSTANCIA, m);
}

static void s1_liberado(uint32_t s1)
{
  MessageDef *m = itti_alloc_new_message(TASK_RRC_ENB, S1AP_UE_CONTEXT_RELEASE_COMPLETE);
  S1AP_UE_CONTEXT_RELEASE_COMPLETE(m).eNB_ue_s1ap_id = s1;
  itti_send_msg_to_task(TASK_S1AP, INSTANCIA, m);
}

static void pedir_liberacion(uint32_t s1, int inactivo)
{
  MessageDef *m = itti_alloc_new_message(TASK_RRC_ENB, S1AP_UE_CONTEXT_RELEASE_REQ);
  S1AP_UE_CONTEXT_RELEASE_REQ(m).eNB_ue_s1ap_id = s1;
  S1AP_UE_CONTEXT_RELEASE_REQ(m).inactivo = inactivo;
  itti_send_msg_to_task(TASK_S1AP, INSTANCIA, m);
}
static void s1_perdido(uint32_t s1) { pedir_liberacion(s1, 0); }
static void s1_inactivo(uint32_t s1) { pedir_liberacion(s1, 1); }

_Static_assert(NB_RRC_MAX_PORTADORES <= GTPV1U_MAX_BEARERS_PER_UE && NB_RRC_MAX_PORTADORES <= S1AP_MAX_E_RAB,
               "los portadores del nucleo caben en GTP-U y en S1AP");

static int crear_tuneles(uint16_t rnti, nb_rrc_portador_t *p, int n)
{
  gtpv1u_enb_create_tunnel_req_t q;
  gtpv1u_enb_create_tunnel_resp_t r;
  memset(&q, 0, sizeof(q));
  memset(&r, 0, sizeof(r));
  q.rnti = rnti;
  q.num_tunnels = n;
  for (int k = 0; k < n; k++) {
    q.eps_bearer_id[k] = p[k].id;
    q.sgw_S1u_teid[k] = p[k].teid;
    q.sgw_addr[k].length = p[k].dir.longitud;
    memcpy(q.sgw_addr[k].buffer, p[k].dir.dir, sizeof(p[k].dir.dir));
  }
  gtpv1u_create_s1u_tunnel(INSTANCIA, &q, &r);
  for (int k = 0; k < r.num_tunnels && k < n; k++) {
    p[k].id = r.eps_bearer_id[k];
    p[k].teid = r.enb_S1u_teid[k];
    p[k].dir.longitud = r.enb_addr.length;
    memcpy(p[k].dir.dir, r.enb_addr.buffer, sizeof(p[k].dir.dir));
  }
  return r.num_tunnels;
}

static void borrar_tuneles(uint16_t rnti, const uint8_t *ids, int n)
{
  MessageDef *m = itti_alloc_new_message(TASK_RRC_ENB, GTPV1U_ENB_DELETE_TUNNEL_REQ);
  memset(&GTPV1U_ENB_DELETE_TUNNEL_REQ(m), 0, sizeof(GTPV1U_ENB_DELETE_TUNNEL_REQ(m)));
  GTPV1U_ENB_DELETE_TUNNEL_REQ(m).rnti = rnti;
  GTPV1U_ENB_DELETE_TUNNEL_REQ(m).num_erab = n;
  for (int k = 0; k < n; k++) GTPV1U_ENB_DELETE_TUNNEL_REQ(m).eps_bearer_id[k] = ids[k];
  itti_send_msg_to_task(TASK_GTPV1_U, INSTANCIA, m);
}

static void aviso(uint16_t rnti, const char *texto, int dato) { LOG_W(RRC, "UE %x: %s (%d)\n", rnti, texto, dato); }

/* ---------------------------------------------------------------- lo que llega */
static void configurar(const RrcConfigurationReq *q)
{
  static const nb_rrc_salida_t salida = {
      .abrir_srb = abrir_srb, .enviar_nas = enviar_nas, .enviar_liberacion = enviar_liberacion,
      .s1_inicial = s1_inicial, .s1_nas = s1_nas, .s1_nas_no_entregado = s1_nas_no_entregado,
      .s1_contexto_hecho = s1_contexto_hecho, .s1_liberado = s1_liberado, .s1_perdido = s1_perdido, .s1_inactivo = s1_inactivo,
      .crear_tuneles = crear_tuneles, .borrar_tuneles = borrar_tuneles, .aviso = aviso};
  AssertFatal(nb_ajustes()->cp_ciot, "cp_ciot = false ya no existe: el eNB solo lleva los datos por NAS (CP-CIoT)\n");
  AssertFatal(nb_rrc_iniciar(&salida, (uint32_t)time(NULL)) == 0, "el nucleo RRC no arranca\n");

  SRB_ToAddModList_NB_r13_t *srb = NULL;
  struct PhysicalConfigDedicated_NB_r13 *fisica = NULL;
  const unsigned n = do_RRCConnectionSetup_NB_IoT(NULL, 0, msg4, 0, &srb, &fisica);
  AssertFatal(n > 0 && n <= sizeof(msg4), "RRCConnectionSetup-NB de %u bytes\n", n);
  nb_si_iniciar(q); /* lo último: configura el MAC, que ya puede pedir el Msg4 */
}

static void contexto_inicial(s1ap_initial_context_setup_req_t *q)
{
  nb_rrc_portador_t p[S1AP_MAX_E_RAB];
  const int n = q->nb_of_e_rabs < S1AP_MAX_E_RAB ? q->nb_of_e_rabs : S1AP_MAX_E_RAB;
  memset(p, 0, sizeof(p));
  for (int k = 0; k < n; k++) {
    const e_rab_t *e = &q->e_rab_param[k];
    p[k].id = e->e_rab_id;
    p[k].teid = e->gtp_teid;
    p[k].dir.longitud = e->sgw_addr.length;
    memcpy(p[k].dir.dir, e->sgw_addr.buffer, sizeof(p[k].dir.dir));
    p[k].nas = (nb_rrc_nas_t){e->nas_pdu.buffer, e->nas_pdu.length};
    if (e->nas_pdu.length) LOG_N(RRC, "CP-CIoT: NAS del Initial Context Setup (%u bytes) por SRB1bis\n", e->nas_pdu.length);
  }
  nb_rrc_contexto_inicial(q->eNB_ue_s1ap_id, p, n);
  for (int k = 0; k < n; k++) free(q->e_rab_param[k].nas_pdu.buffer); /* los copió S1AP para el RRC */
}

/* Con CP-CIoT no hay portadores después del primero: se contesta que no se ha creado ninguno */
static void portador_nuevo(s1ap_e_rab_setup_req_t *q)
{
  const int n = q->nb_e_rabs_tosetup < S1AP_MAX_E_RAB ? q->nb_e_rabs_tosetup : S1AP_MAX_E_RAB;
  LOG_W(RRC, "E-RAB Setup Request con %d portadores: no hay portadores dedicados con CP-CIoT\n", n);
  MessageDef *m = itti_alloc_new_message(TASK_RRC_ENB, S1AP_E_RAB_SETUP_RESP);
  memset(&S1AP_E_RAB_SETUP_RESP(m), 0, sizeof(S1AP_E_RAB_SETUP_RESP(m)));
  S1AP_E_RAB_SETUP_RESP(m).eNB_ue_s1ap_id = q->eNB_ue_s1ap_id;
  S1AP_E_RAB_SETUP_RESP(m).nb_of_e_rabs_failed = n;
  for (int k = 0; k < n; k++) {
    S1AP_E_RAB_SETUP_RESP(m).e_rabs_failed[k].e_rab_id = q->e_rab_setup_params[k].e_rab_id;
    free(q->e_rab_setup_params[k].nas_pdu.buffer);
  }
  itti_send_msg_to_task(TASK_S1AP, INSTANCIA, m);
}

static void atender(MessageDef *m)
{
  switch (ITTI_MSG_ID(m)) {
  case TERMINATE_MESSAGE:
    itti_exit_task();
    break;

  case RRC_CONFIGURATION_REQ:
    configurar(&RRC_CONFIGURATION_REQ(m));
    break;

  case RRC_MAC_CCCH_DATA_IND: {
    const RrcMacCcchDataInd *q = &RRC_MAC_CCCH_DATA_IND(m);
    nb_rrc_identidad_t id;
    uint8_t causa;
    if (q->sdu_size > sizeof(q->sdu) || nb_codec_msg3(q->sdu, q->sdu_size, &id, &causa) != 0)
      LOG_W(RRC, "UE %x: Msg3 de %u bytes que no vale\n", q->rnti, (unsigned)q->sdu_size);
    else
      nb_rrc_peticion(q->rnti, &id, causa);
    break;
  }

  case RRC_MAC_UE_PERDIDO:
    LOG_W(RRC, "UE %x: no contesta; se cierra la conexion\n", RRC_MAC_UE_PERDIDO(m).rnti);
    nb_rrc_perdido(RRC_MAC_UE_PERDIDO(m).rnti);
    break;

  case RRC_MAC_UE_INACTIVO:
    LOG_I(RRC, "UE %x: sin datos; se pide al MME que lo duerma\n", RRC_MAC_UE_INACTIVO(m).rnti);
    nb_rrc_inactivo(RRC_MAC_UE_INACTIVO(m).rnti);
    break;

  case RRC_DCCH_DATA_IND: {
    nb_rrc_ul_t ul;
    void *asn;
    if (nb_codec_ul_dcch(RRC_DCCH_DATA_IND(m).sdu_p, RRC_DCCH_DATA_IND(m).sdu_size, &ul, &asn) != 0)
      LOG_W(RRC, "UE %x: UL-DCCH-NB de %u bytes que no se descodifica\n", RRC_DCCH_DATA_IND(m).rnti,
            (unsigned)RRC_DCCH_DATA_IND(m).sdu_size);
    else
      nb_rrc_subida(RRC_DCCH_DATA_IND(m).rnti, &ul);
    nb_codec_soltar(asn);
    itti_free(ITTI_MSG_ORIGIN_ID(m), RRC_DCCH_DATA_IND(m).sdu_p);
    break;
  }

  case S1AP_DOWNLINK_NAS:
    nb_rrc_bajada_nas(S1AP_DOWNLINK_NAS(m).eNB_ue_s1ap_id,
                      (nb_rrc_nas_t){S1AP_DOWNLINK_NAS(m).nas_pdu.buffer, S1AP_DOWNLINK_NAS(m).nas_pdu.length});
    free(S1AP_DOWNLINK_NAS(m).nas_pdu.buffer);
    break;

  case S1AP_INITIAL_CONTEXT_SETUP_REQ:
    contexto_inicial(&S1AP_INITIAL_CONTEXT_SETUP_REQ(m));
    break;

  case S1AP_E_RAB_SETUP_REQ:
    portador_nuevo(&S1AP_E_RAB_SETUP_REQ(m));
    break;

  case S1AP_UE_CONTEXT_RELEASE_COMMAND:
    nb_rrc_liberar(S1AP_UE_CONTEXT_RELEASE_COMMAND(m).eNB_ue_s1ap_id);
    break;

  case GTPV1U_ENB_DELETE_TUNNEL_RESP: /* no se espera */
    break;

  default:
    LOG_W(RRC, "mensaje sin atender: %s\n", ITTI_MSG_NAME(m));
  }
}

void *rrc_enb_task(void *args)
{
  (void)args;
  itti_mark_task_ready(TASK_RRC_ENB);
  while (1) {
    MessageDef *m;
    itti_receive_msg(TASK_RRC_ENB, &m);
    atender(m);
    itti_free(ITTI_MSG_ORIGIN_ID(m), m);
  }
}

/* ---------------------------------------------------------------- desde MAC, RLC y PDCP, en sus hilos */

/* Msg3: a la tarea RRC, que abre la conexión */
int8_t mac_rrc_data_ind(const module_id_t mod, const int cc, const frame_t trama, const sub_frame_t sf, const rnti_t rnti,
                        const rb_id_t srb, const uint8_t *sdu, const sdu_size_t n, const eNB_flag_t enb, const mac_enb_index_t indice,
                        const uint8_t mbsfn)
{
  (void)mod; (void)srb; (void)enb; (void)indice; (void)mbsfn;
  MessageDef *m = itti_alloc_new_message(TASK_MAC_ENB, RRC_MAC_CCCH_DATA_IND);
  memset(&RRC_MAC_CCCH_DATA_IND(m), 0, sizeof(RRC_MAC_CCCH_DATA_IND(m)));
  const size_t cabe = sizeof(RRC_MAC_CCCH_DATA_IND(m).sdu), k = n < 0 ? 0 : (size_t)n < cabe ? (size_t)n : cabe;
  RRC_MAC_CCCH_DATA_IND(m).frame = trama;
  RRC_MAC_CCCH_DATA_IND(m).sub_frame = sf;
  RRC_MAC_CCCH_DATA_IND(m).rnti = rnti;
  RRC_MAC_CCCH_DATA_IND(m).CC_id = cc;
  RRC_MAC_CCCH_DATA_IND(m).sdu_size = k;
  memcpy(RRC_MAC_CCCH_DATA_IND(m).sdu, sdu, k);
  itti_send_msg_to_task(TASK_RRC_ENB, INSTANCIA, m);
  return 0;
}

/* Msg3: el Msg4 que le corresponde, o NULL si no vale */
uint8_t *mac_rrc_msg3_ind_NB_IoT(uint8_t *sdu, uint16_t rnti, uint32_t n)
{
  nb_rrc_identidad_t id;
  uint8_t causa;
  if (nb_codec_msg3(sdu, n, &id, &causa) == 0) return msg4;
  LOG_W(RRC, "UE %x: Msg3 de %u bytes que no vale\n", rnti, n);
  return NULL;
}

/* SDU de RLC recibido por SRB1 o SRB1bis */
void rrc_data_ind(const protocol_ctxt_t *const c, const rb_id_t srb, const sdu_size_t n, const uint8_t *const sdu)
{
  uint8_t *b = itti_malloc(TASK_PDCP_ENB, TASK_RRC_ENB, n);
  memcpy(b, sdu, n);
  MessageDef *m = itti_alloc_new_message(TASK_PDCP_ENB, RRC_DCCH_DATA_IND);
  RRC_DCCH_DATA_IND(m).frame = c->frame;
  RRC_DCCH_DATA_IND(m).dcch_index = srb;
  RRC_DCCH_DATA_IND(m).sdu_size = n;
  RRC_DCCH_DATA_IND(m).sdu_p = b;
  RRC_DCCH_DATA_IND(m).rnti = c->rnti;
  RRC_DCCH_DATA_IND(m).module_id = c->module_id;
  RRC_DCCH_DATA_IND(m).eNB_index = c->eNB_index;
  itti_send_msg_to_task(TASK_RRC_ENB, INSTANCIA, m);
}

int mac_eNB_get_rrc_status(const module_id_t mod, const rnti_t rnti)
{
  (void)mod;
  return nb_rrc_conectado(rnti) ? RRC_CONNECTED : RRC_INACTIVE;
}
