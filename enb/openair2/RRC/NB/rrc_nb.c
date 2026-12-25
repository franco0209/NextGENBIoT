/* nextGeNBIot (2026): tarea RRC del eNB NB-IoT. Pasa los mensajes de las colas (ITTI) al núcleo (nb/rrc) y hace lo que este
 * pide al MAC y al S1AP. Un solo eNB (instancia 0) y solo CP-CIoT.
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
#include "nb_config_oai.h"
#include "nb_mac.h"
#include "assertions.h"
#include "intertask_interface.h"
#include "UTIL/LOG/log.h"
#include "MESSAGES/asn1_msg_NB_IoT.h"

enum { INSTANCIA = 0 };

static uint8_t msg4[256];        /* RRCConnectionSetup-NB; ceros detrás */
static uint32_t conexion[256];   /* el número que dio el MAC a la última de cada RNTI, que son consecutivos */

/* ---------------------------------------------------------------- lo que pide el núcleo */
static nas_pdu_t copia(nb_rrc_nas_t nas)
{
  nas_pdu_t c = {.buffer = malloc(nas.n ? nas.n : 1), .length = nas.n};
  AssertFatal(c.buffer != NULL, "sin memoria para un NAS de %u bytes\n", nas.n);
  if (nas.n) memcpy(c.buffer, nas.p, nas.n);
  return c;
}

static int enviar_nas(uint16_t rnti, uint8_t tx, nb_rrc_nas_t nas)
{
  uint8_t sdu[NB_RRC_SDU_MAX];
  const size_t n = nb_codec_dl_nas(sdu, sizeof(sdu), tx, nas);
  if (!n) return -1;
  LOG_I(RRC, "UE %x: NAS de bajada (%u bytes) por SRB1bis\n", rnti, nas.n);
  return nb_mac_enviar(rnti, conexion[rnti & 0xFF], sdu, n);
}

static void enviar_liberacion(uint16_t rnti, uint8_t tx)
{
  uint8_t sdu[32];
  const size_t n = nb_codec_liberacion(sdu, sizeof(sdu), tx);
  AssertFatal(n > 0, "RRCConnectionRelease-NB sin codificar\n"); /* es fijo: nada de fuera lo cambia */
  LOG_I(RRC, "UE %x: RRCConnectionRelease-NB\n", rnti);
  if (nb_mac_enviar(rnti, conexion[rnti & 0xFF], sdu, n) != 0 || nb_mac_liberar(rnti, conexion[rnti & 0xFF]) != 0)
    LOG_E(RRC, "UE %x: el MAC no atiende sus mensajes\n", rnti);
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
  for (int k = 0; k < n; k++) {         /* S1AP obliga a dar un extremo de túnel, pero los datos van por NAS: ahí no escucha nadie */
    r->e_rabs[k].e_rab_id = p[k].id;
    r->e_rabs[k].gtp_teid = s1 << 4 | (p[k].id & 15);
    r->e_rabs[k].eNB_addr.length = 4; /* bytes: así lo espera s1ap_eNB_initial_ctxt_resp */
    memcpy(r->e_rabs[k].eNB_addr.buffer, &nb_config()->ip_s1u, 4);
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

_Static_assert(NB_RRC_MAX_PORTADORES <= S1AP_MAX_E_RAB, "los portadores del nucleo caben en S1AP");

static void aviso(uint16_t rnti, const char *texto, int dato) { LOG_W(RRC, "UE %x: %s (%d)\n", rnti, texto, dato); }

/* ---------------------------------------------------------------- lo que llega */
void rrc_nb_configurar(void)
{
  static RrcConfigurationReq q;
  static const nb_rrc_salida_t salida = {
      .enviar_nas = enviar_nas, .enviar_liberacion = enviar_liberacion,
      .s1_inicial = s1_inicial, .s1_nas = s1_nas, .s1_nas_no_entregado = s1_nas_no_entregado,
      .s1_contexto_hecho = s1_contexto_hecho, .s1_liberado = s1_liberado, .s1_perdido = s1_perdido, .s1_inactivo = s1_inactivo,
      .aviso = aviso};
  AssertFatal(nb_ajustes()->cp_ciot, "cp_ciot = false ya no existe: el eNB solo lleva los datos por NAS (CP-CIoT)\n");
  AssertFatal(nb_rrc_iniciar(&salida, (uint32_t)time(NULL)) == 0, "el nucleo RRC no arranca\n");

  const unsigned n = do_RRCConnectionSetup_NB_IoT(msg4, 0);
  AssertFatal(n > 0 && n <= sizeof(msg4), "RRCConnectionSetup-NB de %u bytes\n", n);
  nb_config_para_rrc(&q);
  nb_si_iniciar(&q);                    /* y con ella, el MAC */
}

static void contexto_inicial(s1ap_initial_context_setup_req_t *q)
{
  nb_rrc_portador_t p[S1AP_MAX_E_RAB];
  const int n = q->nb_of_e_rabs < S1AP_MAX_E_RAB ? q->nb_of_e_rabs : S1AP_MAX_E_RAB;
  memset(p, 0, sizeof(p));
  for (int k = 0; k < n; k++) {
    const e_rab_t *e = &q->e_rab_param[k];
    p[k].id = e->e_rab_id;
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

  case RRC_MAC_MSG3: {
    const RrcMacMsg3 *q = &RRC_MAC_MSG3(m);
    conexion[q->rnti & 0xFF] = q->conexion;
    if (nb_rrc_peticion(q->rnti, &q->identidad, q->causa) != 0) nb_mac_liberar(q->rnti, q->conexion);   /* no cabe */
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

  case RRC_MAC_SUBIDA: {
    const RrcMacSubida *q = &RRC_MAC_SUBIDA(m);
    nb_rrc_ul_t ul;
    void *asn;
    if (nb_codec_ul_dcch(q->sdu, q->n, &ul, &asn) != 0)
      LOG_W(RRC, "UE %x: UL-DCCH-NB de %d bytes que no se descodifica\n", q->rnti, q->n);
    else
      nb_rrc_subida(q->rnti, &ul);
    nb_codec_soltar(asn);
    itti_free(ITTI_MSG_ORIGIN_ID(m), q->sdu);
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

/* ---------------------------------------------------------------- lo que manda el MAC, en el hilo de radio */
static void a_la_tarea(MessageDef *m) { itti_send_msg_to_task(TASK_RRC_ENB, INSTANCIA, m); }

const uint8_t *rrc_nb_msg3(uint16_t rnti, uint32_t numero, const uint8_t *ccch, int n)
{
  nb_rrc_identidad_t id;
  uint8_t causa;
  if (nb_codec_msg3(ccch, n, &id, &causa) != 0) {
    LOG_W(RRC, "UE %x: Msg3 de %d bytes que no vale\n", rnti, n);
    return NULL;
  }
  MessageDef *m = itti_alloc_new_message(TASK_MAC_ENB, RRC_MAC_MSG3);
  RRC_MAC_MSG3(m) = (RrcMacMsg3){.rnti = rnti, .causa = causa, .conexion = numero, .identidad = id};
  a_la_tarea(m);
  return msg4;
}

void rrc_nb_sube(uint16_t rnti, const uint8_t *sdu, int n)
{
  MessageDef *m = itti_alloc_new_message(TASK_MAC_ENB, RRC_MAC_SUBIDA);
  RRC_MAC_SUBIDA(m) = (RrcMacSubida){.rnti = rnti, .n = n, .sdu = itti_malloc(TASK_MAC_ENB, TASK_RRC_ENB, n)};
  memcpy(RRC_MAC_SUBIDA(m).sdu, sdu, n); /* lo libera la tarea */
  a_la_tarea(m);
}

void rrc_nb_perdido(uint16_t rnti)
{
  MessageDef *m = itti_alloc_new_message(TASK_MAC_ENB, RRC_MAC_UE_PERDIDO);
  RRC_MAC_UE_PERDIDO(m).rnti = rnti;
  a_la_tarea(m);
}

void rrc_nb_inactivo(uint16_t rnti)
{
  MessageDef *m = itti_alloc_new_message(TASK_MAC_ENB, RRC_MAC_UE_INACTIVO);
  RRC_MAC_UE_INACTIVO(m).rnti = rnti;
  a_la_tarea(m);
}
