/* nextGeNBIot (2026): ver codec_s1ap.h */
#include <stdlib.h>
#include <string.h>
#include "codec_s1ap.h"
#include "S1AP-PDU.h"
#include "S1ap-Cause.h"
#include "S1ap-CauseRadioNetwork.h"
#include "S1ap-E-RABItem.h"
#include "S1ap-E-RABList.h"
#include "S1ap-E-RABSetupItemCtxtSURes.h"
#include "S1ap-E-RABSetupListCtxtSURes.h"
#include "S1ap-E-RABToBeSetupItemBearerSUReq.h"
#include "S1ap-E-RABToBeSetupItemCtxtSUReq.h"
#include "S1ap-E-RABToBeSetupListCtxtSUReq.h"
#include "S1ap-ENBname.h"
#include "S1ap-EUTRAN-CGI.h"
#include "S1ap-GUMMEI.h"
#include "S1ap-Global-ENB-ID.h"
#include "S1ap-IE.h"
#include "S1ap-InitialUEMessage.h"
#include "S1ap-NAS-PDU.h"
#include "S1ap-PagingDRX.h"
#include "S1ap-ProcedureCode.h"
#include "S1ap-ProtocolIE-ID.h"
#include "S1ap-RRC-Establishment-Cause.h"
#include "S1ap-ResetType.h"
#include "S1ap-S-TMSI.h"
#include "S1ap-SupportedTAs-Item.h"
#include "S1ap-SupportedTAs.h"
#include "S1ap-TAI.h"
#include "S1ap-TAIItem.h"
#include "S1ap-TAIList.h"
#include "S1ap-TimeToWait.h"
#include "S1ap-UE-S1AP-ID-pair.h"
#include "S1ap-UE-S1AP-IDs.h"
#include "S1ap-UE-associatedLogicalS1-ConnectionItem.h"
#include "S1ap-UE-associatedLogicalS1-ConnectionListRes.h"
#include "S1ap-UE-associatedLogicalS1-ConnectionListResAck.h"
#include "S1ap-UEIdentityIndexValue.h"
#include "S1ap-UEPagingID.h"

#define ID(x) S1ap_ProtocolIE_ID_id_##x
#define PROC(x) S1ap_ProcedureCode_id_##x
enum { RECHAZAR = S1ap_Criticality_reject, IGNORAR = S1ap_Criticality_ignore };

/* Todos los mensajes son la misma secuencia: una lista de IE. Con el tipo de uno valen todos */
typedef S1ap_InitialUEMessage_t cuerpo_t;
#define CUERPO asn_DEF_S1ap_InitialUEMessage
#define LISTA(c) (&(c)->s1ap_InitialUEMessage_ies.list)

s1_plmn_t s1_plmn(int mcc, int mnc, int cifras)
{
  const int a = mcc / 100 % 10, b = mcc / 10 % 10, c = mcc % 10;
  if (cifras == 3) return (s1_plmn_t){{b << 4 | a, mnc % 10 << 4 | c, mnc / 10 % 10 << 4 | mnc / 100 % 10}};
  return (s1_plmn_t){{b << 4 | a, 0xF0 | c, mnc % 10 << 4 | mnc / 10 % 10}};
}

/* ---------------------------------------------------------------- codificar */
/* Cadenas que apuntan a memoria de quien llama: solo se leen y no se liberan */
static OCTET_STRING_t oct(const void *p, int n) { return (OCTET_STRING_t){.buf = (uint8_t *)p, .size = n}; }
static BIT_STRING_t bit(const void *p, int bits) { return (BIT_STRING_t){.buf = (uint8_t *)p, .size = (bits + 7) / 8, .bits_unused = (8 - bits % 8) % 8}; }

/* Añade un IE a una lista de asn1c. Los errores se suman en *mal */
static void poner(void *lista, int *mal, long id, long criticidad, asn_TYPE_descriptor_t *tipo, const void *valor)
{
  S1ap_IE_t *ie = calloc(1, sizeof(*ie));
  if (!ie) { *mal = 1; return; }
  ie->id = id;
  ie->criticality = criticidad;
  if (ANY_fromType_aper(&ie->value, tipo, (void *)valor) != 0 || asn_sequence_add(lista, ie) != 0) {
    ASN_STRUCT_FREE(asn_DEF_S1ap_IE, ie);
    *mal = 1;
  }
}

typedef struct { cuerpo_t c; int mal; } obra_t;
#define PON(o, id, crit, tipo, valor) poner(LISTA(&(o)->c), &(o)->mal, ID(id), crit, &asn_DEF_S1ap_##tipo, valor)

static void poner_ids(obra_t *o, long criticidad, uint32_t mme, uint32_t enb)
{
  const S1ap_MME_UE_S1AP_ID_t m = mme;
  const S1ap_ENB_UE_S1AP_ID_t e = enb;
  PON(o, MME_UE_S1AP_ID, criticidad, MME_UE_S1AP_ID, &m);
  PON(o, eNB_UE_S1AP_ID, criticidad, ENB_UE_S1AP_ID, &e);
}

static void poner_causa(obra_t *o, S1ap_CauseRadioNetwork_t radio)
{
  S1ap_Cause_t c = {.present = S1ap_Cause_PR_radioNetwork};
  c.choice.radioNetwork = radio;
  PON(o, Cause, IGNORAR, Cause, &c);
}

static void poner_sitio(obra_t *o, const s1_celda_t *c, int cgi_antes, long criticidad_tai)
{
  const uint8_t tac[2] = {c->tac >> 8, c->tac}, celda[4] = {c->enb >> 12, c->enb >> 4, c->enb << 4, 0};
  S1ap_TAI_t tai = {.pLMNidentity = oct(c->plmn.b, 3), .tAC = oct(tac, 2)};
  S1ap_EUTRAN_CGI_t cgi = {.pLMNidentity = oct(c->plmn.b, 3), .cell_ID = bit(celda, 28)};
  if (cgi_antes) PON(o, EUTRAN_CGI, IGNORAR, EUTRAN_CGI, &cgi);
  PON(o, TAI, criticidad_tai, TAI, &tai);
  if (!cgi_antes) PON(o, EUTRAN_CGI, IGNORAR, EUTRAN_CGI, &cgi);
}

static size_t acabar(uint8_t *b, obra_t *o, int respuesta, long procedimiento, long criticidad)
{
  S1AP_PDU_t pdu;
  size_t n = 0;
  memset(&pdu, 0, sizeof(pdu));
  pdu.present = respuesta ? S1AP_PDU_PR_successfulOutcome : S1AP_PDU_PR_initiatingMessage;
  /* las dos variantes tienen los mismos campos, en el mismo orden */
  S1ap_InitiatingMessage_t *m = &pdu.choice.initiatingMessage;
  if (!o->mal && ANY_fromType_aper(&m->value, &CUERPO, &o->c) == 0) {
    m->procedureCode = procedimiento;
    m->criticality = criticidad;
    void *p = NULL;
    const ssize_t r = aper_encode_to_new_buffer(&asn_DEF_S1AP_PDU, 0, &pdu, &p);
    if (r > 0 && r <= S1_PDU_MAX) memcpy(b, p, n = r);
    free(p);
  }
  free(m->value.buf);
  ASN_STRUCT_FREE_CONTENTS_ONLY(CUERPO, &o->c);
  return n;
}
_Static_assert(sizeof(S1ap_InitiatingMessage_t) == sizeof(S1ap_SuccessfulOutcome_t), "las dos variantes son iguales");

#define OBRA(o) obra_t o; memset(&o, 0, sizeof(o))

size_t s1_cod_setup(uint8_t *b, const s1_celda_t *c)
{
  OBRA(o);
  const uint8_t enb[3] = {c->enb >> 12, c->enb >> 4, c->enb << 4}, tac[2] = {c->tac >> 8, c->tac};
  S1ap_Global_ENB_ID_t g = {.pLMNidentity = oct(c->plmn.b, 3)};
  g.eNB_ID.present = S1ap_ENB_ID_PR_macroENB_ID;
  g.eNB_ID.choice.macroENB_ID = bit(enb, 20);
  PON(&o, Global_ENB_ID, RECHAZAR, Global_ENB_ID, &g);
  if (c->nombre && *c->nombre) {
    const size_t n = strlen(c->nombre);
    S1ap_ENBname_t x = oct(c->nombre, n < 150 ? n : 150);
    PON(&o, eNBname, IGNORAR, ENBname, &x);
  }
  S1ap_PLMNidentity_t plmn = oct(c->plmn.b, 3), *plmns[1] = {&plmn};
  S1ap_SupportedTAs_Item_t ta, *tas[1] = {&ta};
  S1ap_SupportedTAs_t lista;
  memset(&ta, 0, sizeof(ta));
  memset(&lista, 0, sizeof(lista));
  ta.tAC = oct(tac, 2);
  ta.broadcastPLMNs.list.array = plmns;
  ta.broadcastPLMNs.list.count = 1;
  lista.list.array = (void *)tas;
  lista.list.count = 1;
  PON(&o, SupportedTAs, RECHAZAR, SupportedTAs, &lista);
  const S1ap_PagingDRX_t drx = c->drx;
  PON(&o, DefaultPagingDRX, IGNORAR, PagingDRX, &drx);
  return acabar(b, &o, 0, PROC(S1Setup), RECHAZAR);
}

size_t s1_cod_inicial(uint8_t *b, const s1_celda_t *c, const s1_inicial_t *m)
{
  OBRA(o);
  const S1ap_ENB_UE_S1AP_ID_t enb = m->enb;
  const S1ap_NAS_PDU_t nas = oct(m->nas.p, m->nas.n);
  const S1ap_RRC_Establishment_Cause_t causa = m->causa;
  PON(&o, eNB_UE_S1AP_ID, RECHAZAR, ENB_UE_S1AP_ID, &enb);
  PON(&o, NAS_PDU, RECHAZAR, NAS_PDU, &nas);
  poner_sitio(&o, c, 0, RECHAZAR);
  PON(&o, RRC_Establishment_Cause, IGNORAR, RRC_Establishment_Cause, &causa);
  if (m->hay_tmsi) {
    const uint8_t t[4] = {m->m_tmsi >> 24, m->m_tmsi >> 16, m->m_tmsi >> 8, m->m_tmsi};
    const S1ap_S_TMSI_t x = {.mMEC = oct(&m->mmec, 1), .m_TMSI = oct(t, 4)};
    PON(&o, S_TMSI, RECHAZAR, S_TMSI, &x);
  }
  if (m->hay_gummei) {
    const uint8_t g[2] = {m->g_grupo >> 8, m->g_grupo};
    const S1ap_GUMMEI_t x = {.pLMN_Identity = oct(m->g_plmn.b, 3), .mME_Group_ID = oct(g, 2), .mME_Code = oct(&m->g_mmec, 1)};
    PON(&o, GUMMEI_ID, RECHAZAR, GUMMEI, &x);
  }
  return acabar(b, &o, 0, PROC(initialUEMessage), RECHAZAR);
}

size_t s1_cod_nas(uint8_t *b, const s1_celda_t *c, uint32_t mme, uint32_t enb, s1_nas_t nas)
{
  OBRA(o);
  const S1ap_NAS_PDU_t x = oct(nas.p, nas.n);
  poner_ids(&o, RECHAZAR, mme, enb);
  PON(&o, NAS_PDU, RECHAZAR, NAS_PDU, &x);
  poner_sitio(&o, c, 1, IGNORAR);
  return acabar(b, &o, 0, PROC(uplinkNASTransport), IGNORAR);
}

size_t s1_cod_no_entregado(uint8_t *b, uint32_t mme, uint32_t enb, s1_nas_t nas)
{
  OBRA(o);
  const S1ap_NAS_PDU_t x = oct(nas.p, nas.n);
  poner_ids(&o, RECHAZAR, mme, enb);
  PON(&o, NAS_PDU, IGNORAR, NAS_PDU, &x);
  poner_causa(&o, S1ap_CauseRadioNetwork_radio_connection_with_ue_lost);
  return acabar(b, &o, 0, PROC(NASNonDeliveryIndication), IGNORAR);
}

size_t s1_cod_contexto(uint8_t *b, uint32_t mme, uint32_t enb, const s1_portador_t *p, int n)
{
  OBRA(o);
  S1ap_E_RABSetupListCtxtSURes_t lista;
  memset(&lista, 0, sizeof(lista));
  poner_ids(&o, IGNORAR, mme, enb);
  for (int k = 0; k < n; k++) {
    const uint8_t teid[4] = {p[k].teid >> 24, p[k].teid >> 16, p[k].teid >> 8, p[k].teid};
    const S1ap_E_RABSetupItemCtxtSURes_t x = {.e_RAB_ID = p[k].id, .transportLayerAddress = bit(p[k].dir, p[k].bits), .gTP_TEID = oct(teid, 4)};
    poner(&lista.list, &o.mal, ID(E_RABSetupItemCtxtSURes), IGNORAR, &asn_DEF_S1ap_E_RABSetupItemCtxtSURes, &x);
  }
  PON(&o, E_RABSetupListCtxtSURes, IGNORAR, E_RABSetupListCtxtSURes, &lista);
  ASN_STRUCT_FREE_CONTENTS_ONLY(asn_DEF_S1ap_E_RABSetupListCtxtSURes, &lista);
  return acabar(b, &o, 1, PROC(InitialContextSetup), RECHAZAR);
}

size_t s1_cod_portadores_no(uint8_t *b, uint32_t mme, uint32_t enb, const uint8_t *ids, int n)
{
  OBRA(o);
  S1ap_E_RABList_t lista;
  memset(&lista, 0, sizeof(lista));
  poner_ids(&o, IGNORAR, mme, enb);
  for (int k = 0; k < n; k++) {
    S1ap_E_RABItem_t x = {.e_RAB_ID = ids[k], .cause = {.present = S1ap_Cause_PR_radioNetwork}};
    x.cause.choice.radioNetwork = S1ap_CauseRadioNetwork_radio_resources_not_available;
    poner(&lista.list, &o.mal, ID(E_RABItem), IGNORAR, &asn_DEF_S1ap_E_RABItem, &x);
  }
  if (n) PON(&o, E_RABFailedToSetupListBearerSURes, IGNORAR, E_RABList, &lista);
  ASN_STRUCT_FREE_CONTENTS_ONLY(asn_DEF_S1ap_E_RABList, &lista);
  return acabar(b, &o, 1, PROC(E_RABSetup), RECHAZAR);
}

size_t s1_cod_pide_liberar(uint8_t *b, uint32_t mme, uint32_t enb, int inactivo)
{
  OBRA(o);
  poner_ids(&o, RECHAZAR, mme, enb);
  poner_causa(&o, inactivo ? S1ap_CauseRadioNetwork_user_inactivity : S1ap_CauseRadioNetwork_radio_connection_with_ue_lost);
  return acabar(b, &o, 0, PROC(UEContextReleaseRequest), RECHAZAR);
}

size_t s1_cod_liberado(uint8_t *b, uint32_t mme, uint32_t enb)
{
  OBRA(o);
  poner_ids(&o, IGNORAR, mme, enb);
  return acabar(b, &o, 1, PROC(UEContextRelease), RECHAZAR);
}

size_t s1_cod_error(uint8_t *b, uint32_t mme, uint32_t enb)
{
  OBRA(o);
  poner_ids(&o, IGNORAR, mme, enb);
  poner_causa(&o, S1ap_CauseRadioNetwork_unknown_pair_ue_s1ap_id);
  return acabar(b, &o, 0, PROC(ErrorIndication), IGNORAR);
}

size_t s1_cod_reiniciado(uint8_t *b, const s1_par_t *p, int n)
{
  OBRA(o);
  S1ap_UE_associatedLogicalS1_ConnectionListResAck_t lista;
  memset(&lista, 0, sizeof(lista));
  for (int k = 0; k < n; k++) {
    S1ap_MME_UE_S1AP_ID_t mme = p[k].mme;
    S1ap_ENB_UE_S1AP_ID_t enb = p[k].enb;
    const S1ap_UE_associatedLogicalS1_ConnectionItem_t x = {.mME_UE_S1AP_ID = p[k].hay_mme ? &mme : NULL,
                                                           .eNB_UE_S1AP_ID = p[k].hay_enb ? &enb : NULL};
    poner(&lista.list, &o.mal, ID(UE_associatedLogicalS1_ConnectionItem), IGNORAR, &asn_DEF_S1ap_UE_associatedLogicalS1_ConnectionItem, &x);
  }
  if (n) PON(&o, UE_associatedLogicalS1_ConnectionListResAck, IGNORAR, UE_associatedLogicalS1_ConnectionListResAck, &lista);
  ASN_STRUCT_FREE_CONTENTS_ONLY(asn_DEF_S1ap_UE_associatedLogicalS1_ConnectionListResAck, &lista);
  return acabar(b, &o, 1, PROC(Reset), RECHAZAR);
}

/* ---------------------------------------------------------------- descodificar */
/* El valor de un IE. NULL si no es de ese tipo. Lo libera quien llama */
static void *valor(S1ap_IE_t *ie, asn_TYPE_descriptor_t *tipo)
{
  void *v = NULL;
  return ie && ANY_to_type_aper(&ie->value, tipo, &v) == 0 ? v : NULL;
}

static S1ap_IE_t *buscar(cuerpo_t *c, long id)
{
  for (int k = 0; k < LISTA(c)->count; k++)
    if (LISTA(c)->array[k]->id == id) return LISTA(c)->array[k];
  return NULL;
}
#define VALOR(c, id, tipo) ((S1ap_##tipo##_t *)valor(buscar(c, ID(id)), &asn_DEF_S1ap_##tipo))

static int leer_ids(cuerpo_t *c, s1_par_t *id)
{
  S1ap_MME_UE_S1AP_ID_t *m = VALOR(c, MME_UE_S1AP_ID, MME_UE_S1AP_ID);
  S1ap_ENB_UE_S1AP_ID_t *e = VALOR(c, eNB_UE_S1AP_ID, ENB_UE_S1AP_ID);
  if (m) { id->mme = (uint32_t)*m; id->hay_mme = 1; }
  if (e) { id->enb = (uint32_t)*e; id->hay_enb = 1; }
  free(m);
  free(e);
  return id->hay_mme && id->hay_enb ? 0 : -1;
}

/* Solo sirve para el registro: una causa de otra versión de la norma no estropea el mensaje */
static void leer_causa(cuerpo_t *c, s1_causa_t *x)
{
  S1ap_Cause_t *q = VALOR(c, Cause, Cause);
  x->valor = -1;
  if (!q) return;
  x->grupo = q->present;
  x->valor = (int)q->choice.misc;   /* en las cinco ramas es el mismo entero */
  ASN_STRUCT_FREE(asn_DEF_S1ap_Cause, q);
}

/* Lista de portadores de Initial Context Setup o de E-RAB Setup. Con uno que no se entienda no vale ninguna */
static int leer_portadores(cuerpo_t *c, s1_mensaje_t *m)
{
  const int inicial = m->tipo == S1_CONTEXTO;
  S1ap_E_RABToBeSetupListCtxtSUReq_t *l =
      valor(buscar(c, inicial ? ID(E_RABToBeSetupListCtxtSUReq) : ID(E_RABToBeSetupListBearerSUReq)), &asn_DEF_S1ap_E_RABToBeSetupListCtxtSUReq);
  int mal = !l || l->list.count < 1 || l->list.count > S1_MAX_PORTADORES;
  for (int k = 0; !mal && k < l->list.count; k++) {
    S1ap_IE_t *ie = l->list.array[k];
    s1_portador_t *p = &m->portador[k];
    const S1ap_NAS_PDU_t *nas = NULL;
    const S1ap_TransportLayerAddress_t *dir;
    const S1ap_GTP_TEID_t *teid;
    void *v;
    if (ie->id != (inicial ? ID(E_RABToBeSetupItemCtxtSUReq) : ID(E_RABToBeSetupItemBearerSUReq)) ||
        !(v = valor(ie, inicial ? &asn_DEF_S1ap_E_RABToBeSetupItemCtxtSUReq : &asn_DEF_S1ap_E_RABToBeSetupItemBearerSUReq))) {
      mal = 1;
      break;
    }
    m->asn[m->n_asn++] = v;
    if (inicial) {
      const S1ap_E_RABToBeSetupItemCtxtSUReq_t *x = v;
      p->id = (uint8_t)x->e_RAB_ID; dir = &x->transportLayerAddress; teid = &x->gTP_TEID; nas = x->nAS_PDU;
    } else {
      const S1ap_E_RABToBeSetupItemBearerSUReq_t *x = v;
      p->id = (uint8_t)x->e_RAB_ID; dir = &x->transportLayerAddress; teid = &x->gTP_TEID; nas = &x->nAS_PDU;
    }
    if (teid->size != 4 || dir->size < 1 || dir->size > (int)sizeof(p->dir)) { mal = 1; break; }
    p->teid = (uint32_t)teid->buf[0] << 24 | (uint32_t)teid->buf[1] << 16 | (uint32_t)teid->buf[2] << 8 | teid->buf[3];
    p->bits = (uint8_t)(dir->size * 8 - dir->bits_unused);
    memcpy(p->dir, dir->buf, dir->size);
    if (nas) p->nas = (s1_nas_t){nas->buf, (uint32_t)nas->size};
    m->n_portadores++;
  }
  if (l) ASN_STRUCT_FREE(asn_DEF_S1ap_E_RABToBeSetupListCtxtSUReq, l);
  return mal ? -1 : 0;
}

static int leer_liberar(cuerpo_t *c, s1_par_t *id)
{
  S1ap_UE_S1AP_IDs_t *x = VALOR(c, UE_S1AP_IDs, UE_S1AP_IDs);
  if (!x) return -1;
  if (x->present == S1ap_UE_S1AP_IDs_PR_uE_S1AP_ID_pair) {
    *id = (s1_par_t){1, 1, (uint32_t)x->choice.uE_S1AP_ID_pair.eNB_UE_S1AP_ID, (uint32_t)x->choice.uE_S1AP_ID_pair.mME_UE_S1AP_ID};
  } else if (x->present == S1ap_UE_S1AP_IDs_PR_mME_UE_S1AP_ID) {
    *id = (s1_par_t){0, 1, 0, (uint32_t)x->choice.mME_UE_S1AP_ID};
  }
  ASN_STRUCT_FREE(asn_DEF_S1ap_UE_S1AP_IDs, x);
  return id->hay_mme ? 0 : -1;
}

static int leer_reinicio(cuerpo_t *c, s1_mensaje_t *m)
{
  S1ap_ResetType_t *x = VALOR(c, ResetType, ResetType);
  int mal = !x || x->present == S1ap_ResetType_PR_NOTHING;
  if (!mal && x->present == S1ap_ResetType_PR_partOfS1_Interface) {
    const S1ap_UE_associatedLogicalS1_ConnectionListRes_t *l = &x->choice.partOfS1_Interface;
    mal = l->list.count < 1 || l->list.count > S1_MAX_REINICIO;
    for (int k = 0; !mal && k < l->list.count; k++) {
      S1ap_UE_associatedLogicalS1_ConnectionItem_t *q = valor(l->list.array[k], &asn_DEF_S1ap_UE_associatedLogicalS1_ConnectionItem);
      if (!q) { mal = 1; break; }
      s1_par_t *p = &m->reinicio[m->n_reinicio++];
      if (q->eNB_UE_S1AP_ID) { p->hay_enb = 1; p->enb = (uint32_t)*q->eNB_UE_S1AP_ID; }
      if (q->mME_UE_S1AP_ID) { p->hay_mme = 1; p->mme = (uint32_t)*q->mME_UE_S1AP_ID; }
      ASN_STRUCT_FREE(asn_DEF_S1ap_UE_associatedLogicalS1_ConnectionItem, q);
    }
  }
  if (x) ASN_STRUCT_FREE(asn_DEF_S1ap_ResetType, x);
  return mal ? -1 : 0;
}

static int leer_aviso(cuerpo_t *c, s1_mensaje_t *m)
{
  S1ap_UEIdentityIndexValue_t *i = VALOR(c, UEIdentityIndexValue, UEIdentityIndexValue);
  S1ap_UEPagingID_t *u = VALOR(c, UEPagingID, UEPagingID);
  S1ap_TAIList_t *l = VALOR(c, TAIList, TAIList);
  const S1ap_S_TMSI_t *t = u && u->present == S1ap_UEPagingID_PR_s_TMSI ? &u->choice.s_TMSI : NULL;
  int mal = !i || i->size != 2 || !t || t->mMEC.size != 1 || t->m_TMSI.size != 4 || !l || l->list.count > S1_MAX_ZONAS;
  if (!mal) {
    const uint8_t *b = t->m_TMSI.buf;
    m->indice = (uint16_t)(i->buf[0] << 2 | i->buf[1] >> 6);
    m->mmec = t->mMEC.buf[0];
    m->m_tmsi = (uint32_t)b[0] << 24 | (uint32_t)b[1] << 16 | (uint32_t)b[2] << 8 | b[3];
  }
  for (int k = 0; !mal && k < l->list.count; k++) {
    S1ap_TAIItem_t *z = l->list.array[k]->id == ID(TAIItem) ? valor(l->list.array[k], &asn_DEF_S1ap_TAIItem) : NULL;
    if (!z || z->tAI.pLMNidentity.size != 3 || z->tAI.tAC.size != 2) mal = 1;
    else {
      s1_zona_t *s = &m->zona[m->n_zonas++];
      memcpy(s->plmn.b, z->tAI.pLMNidentity.buf, 3);
      s->tac = (uint16_t)(z->tAI.tAC.buf[0] << 8 | z->tAI.tAC.buf[1]);
    }
    if (z) ASN_STRUCT_FREE(asn_DEF_S1ap_TAIItem, z);
  }
  if (i) ASN_STRUCT_FREE(asn_DEF_S1ap_UEIdentityIndexValue, i);
  if (u) ASN_STRUCT_FREE(asn_DEF_S1ap_UEPagingID, u);
  if (l) ASN_STRUCT_FREE(asn_DEF_S1ap_TAIList, l);
  return mal ? -1 : 0;
}

static int leer(cuerpo_t *c, s1_mensaje_t *m)
{
  leer_causa(c, &m->causa);
  switch (m->tipo) {
  case S1_SETUP_NO: {
    static const int segundos[] = {1, 2, 5, 10, 20, 60};
    S1ap_TimeToWait_t *t = VALOR(c, TimeToWait, TimeToWait);
    if (t && *t >= 0 && *t < 6) m->espera_ms = segundos[*t] * 1000;
    free(t);
    return 0;
  }
  case S1_NAS: {
    S1ap_NAS_PDU_t *nas = VALOR(c, NAS_PDU, NAS_PDU);
    if (!nas) return -1;
    m->asn[m->n_asn++] = nas;
    m->nas = (s1_nas_t){nas->buf, (uint32_t)nas->size};
    return leer_ids(c, &m->id);
  }
  case S1_CONTEXTO:
  case S1_PORTADORES:
    return leer_ids(c, &m->id) || leer_portadores(c, m) ? -1 : 0;
  case S1_LIBERAR:
    return leer_liberar(c, &m->id);
  case S1_REINICIO:
    return leer_reinicio(c, m);
  case S1_AVISO:
    return leer_aviso(c, m);
  case S1_ERROR:
    leer_ids(c, &m->id);          /* las dos son opcionales */
    return 0;
  default:
    return 0;
  }
}

int s1_descodificar(const uint8_t *b, size_t n, s1_mensaje_t *m)
{
  S1AP_PDU_t *pdu = NULL;
  int r = -1;
  memset(m, 0, sizeof(*m));
  if (aper_decode(NULL, &asn_DEF_S1AP_PDU, (void **)&pdu, b, n, 0, 0).code == RC_OK && pdu && pdu->present != S1AP_PDU_PR_NOTHING) {
    S1ap_InitiatingMessage_t *q = &pdu->choice.initiatingMessage;   /* igual en las tres variantes */
    const long p = m->procedimiento = (int)q->procedureCode;
    if (pdu->present == S1AP_PDU_PR_initiatingMessage)
      m->tipo = p == PROC(downlinkNASTransport) ? S1_NAS : p == PROC(InitialContextSetup) ? S1_CONTEXTO : p == PROC(E_RABSetup) ? S1_PORTADORES
              : p == PROC(UEContextRelease) ? S1_LIBERAR : p == PROC(Reset) ? S1_REINICIO : p == PROC(ErrorIndication) ? S1_ERROR
              : p == PROC(Paging) ? S1_AVISO : S1_OTRO;
    else if (p == PROC(S1Setup))
      m->tipo = pdu->present == S1AP_PDU_PR_successfulOutcome ? S1_SETUP_SI : S1_SETUP_NO;
    cuerpo_t *c = NULL;
    if (m->tipo == S1_OTRO || m->tipo == S1_SETUP_SI) r = 0;        /* de la respuesta no se usa nada */
    else if (ANY_to_type_aper(&q->value, &CUERPO, (void **)&c) == 0 && c) r = leer(c, m);
    if (c) ASN_STRUCT_FREE(CUERPO, c);
  }
  if (pdu) ASN_STRUCT_FREE(asn_DEF_S1AP_PDU, pdu);
  return r;
}
_Static_assert(sizeof(S1ap_InitiatingMessage_t) == sizeof(S1ap_UnsuccessfulOutcome_t), "las tres variantes son iguales");

void s1_soltar(s1_mensaje_t *m)
{
  asn_TYPE_descriptor_t *tipo = m->tipo == S1_NAS ? &asn_DEF_S1ap_NAS_PDU : m->tipo == S1_CONTEXTO ? &asn_DEF_S1ap_E_RABToBeSetupItemCtxtSUReq
                                                                                                  : &asn_DEF_S1ap_E_RABToBeSetupItemBearerSUReq;
  for (int k = 0; k < m->n_asn; k++) ASN_STRUCT_FREE(*tipo, m->asn[k]);
  m->n_asn = 0;
}
