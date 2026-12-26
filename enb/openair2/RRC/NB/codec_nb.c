/* nextGeNBIot (2026): ver codec_nb.h. Aquí se comprueba todo lo que viene del módem: el núcleo solo ve valores válidos. */
#include <string.h>
#include "codec_nb.h"
#include "codec_asn.h"
#include "UL-CCCH-Message-NB.h"
#include "nb_ajustes.h"
#include "DL-CCCH-Message-NB.h"
#include "SRB-ToAddMod-NB-r13.h"
#include "SRB-ToAddModList-NB-r13.h"
#include "PhysicalConfigDedicated-NB-r13.h"
#include "NPDCCH-ConfigDedicated-NB-r13.h"
#include "NPUSCH-ConfigDedicated-NB-r13.h"
#include "UplinkPowerControlDedicated-NB-r13.h"
#include "UL-DCCH-Message-NB.h"
#include "DL-DCCH-Message-NB.h"
#include "PCCH-Message-NB.h"
#include "PagingRecord-NB-r13.h"
#include "PagingRecordList-NB-r13.h"

/* Los n primeros bits de un BIT STRING, el primero en el más significativo */
static uint64_t bits(const BIT_STRING_t *b, int n)
{
  uint64_t v = 0;
  for (int k = 0; k < n; k++) v = v << 1 | (k / 8 < b->size ? b->buf[k / 8] >> (7 - k % 8) & 1 : 0);
  return v;
}

int nb_codec_msg3(const uint8_t *sdu, size_t n, nb_rrc_identidad_t *id, uint8_t *causa)
{
  UL_CCCH_Message_NB_t *m = NULL;
  if (!sdu || !n) return -1;
  const asn_dec_rval_t leido = uper_decode(NULL, &asn_DEF_UL_CCCH_Message_NB, (void **)&m, sdu, n, 0, 0);
  if (leido.code != RC_OK || !m || m->message.present != UL_CCCH_MessageType_NB_PR_c1 ||
      m->message.choice.c1.present != UL_CCCH_MessageType_NB__c1_PR_rrcConnectionRequest_r13 ||
      m->message.choice.c1.choice.rrcConnectionRequest_r13.criticalExtensions.present !=
          RRCConnectionRequest_NB__criticalExtensions_PR_rrcConnectionRequest_r13) {
    if (m) ASN_STRUCT_FREE(asn_DEF_UL_CCCH_Message_NB, m);
    return -1;
  }
  const RRCConnectionRequest_NB_r13_IEs_t *q =
      &m->message.choice.c1.choice.rrcConnectionRequest_r13.criticalExtensions.choice.rrcConnectionRequest_r13;
  int mal = q->establishmentCause_r13 < 0 || q->establishmentCause_r13 > 7;
  memset(id, 0, sizeof(*id));
  *causa = mal ? 0 : (uint8_t)q->establishmentCause_r13;
  switch (q->ue_Identity_r13.present) {
  case InitialUE_Identity_PR_s_TMSI:
    id->tipo = NB_RRC_ID_S_TMSI;
    id->mmec = (uint8_t)bits(&q->ue_Identity_r13.choice.s_TMSI.mmec, 8);
    id->m_tmsi = (uint32_t)bits(&q->ue_Identity_r13.choice.s_TMSI.m_TMSI, 32);
    break;
  case InitialUE_Identity_PR_randomValue:
    id->tipo = NB_RRC_ID_ALEATORIA;
    id->aleatoria = bits(&q->ue_Identity_r13.choice.randomValue, 40);
    break;
  default:
    mal = 1;
  }
  ASN_STRUCT_FREE(asn_DEF_UL_CCCH_Message_NB, m);
  return mal ? -1 : 0;
}

/* n cifras decimales; -1 si alguna no lo es: van en 4 bits y ASN.1 deja pasar de 10 a 15 */
static int cifras(MCC_MNC_Digit_t *const *c, int n)
{
  int v = 0;
  for (int k = 0; k < n; k++) {
    if (*c[k] < 0 || *c[k] > 9) return -1;
    v = v * 10 + (int)*c[k];
  }
  return v;
}

/* Con un PLMN imposible se deja sin MME, como si el módem no lo hubiera mandado */
static void leer_mme(const RegisteredMME_t *r, nb_rrc_mme_t *mme)
{
  const struct PLMN_Identity *p = r->plmn_Identity;
  if (p) {
    const int mnc = p->mnc.list.count == 2 || p->mnc.list.count == 3 ? cifras(p->mnc.list.array, p->mnc.list.count) : -1;
    const int mcc = !p->mcc ? 0 : p->mcc->list.count == 3 ? cifras(p->mcc->list.array, 3) : -1;
    if (mnc < 0 || mcc < 0) return;
    mme->hay_mcc = p->mcc != NULL;
    mme->mcc = (uint16_t)mcc;
    mme->hay_mnc = 1;
    mme->mnc = (uint16_t)mnc;
    mme->mnc_cifras = (uint8_t)p->mnc.list.count;
  }
  mme->hay = 1;
  mme->grupo = (uint16_t)bits(&r->mmegi, 16);
  mme->mmec = (uint8_t)bits(&r->mmec, 8);
}

int nb_codec_ul_dcch(const uint8_t *sdu, size_t n, nb_rrc_ul_t *m, void **asn)
{
  UL_DCCH_Message_NB_t *u = NULL;
  *asn = NULL;
  memset(m, 0, sizeof(*m));
  if (!sdu || !n) return -1;
  /* O25: con el tamaño del SDU, y entero */
  if (uper_decode(NULL, &asn_DEF_UL_DCCH_Message_NB, (void **)&u, sdu, n, 0, 0).code != RC_OK || !u) {
    if (u) ASN_STRUCT_FREE(asn_DEF_UL_DCCH_Message_NB, u);
    return -1;
  }
  m->tipo = NB_RRC_UL_OTRO;
  m->original = -1;
  if (u->message.present == UL_DCCH_MessageType_NB_PR_c1) {
    m->original = (int)u->message.choice.c1.present;
    if (u->message.choice.c1.present == UL_DCCH_MessageType_NB__c1_PR_rrcConnectionSetupComplete_r13) {
      const RRCConnectionSetupComplete_NB_t *c = &u->message.choice.c1.choice.rrcConnectionSetupComplete_r13;
      if (c->criticalExtensions.present == RRCConnectionSetupComplete_NB__criticalExtensions_PR_rrcConnectionSetupComplete_r13) {
        const RRCConnectionSetupComplete_NB_r13_IEs_t *e = &c->criticalExtensions.choice.rrcConnectionSetupComplete_r13;
        m->tipo = NB_RRC_UL_SETUP_COMPLETE;
        m->nas = (nb_rrc_nas_t){e->dedicatedInfoNAS_r13.buf, (uint32_t)e->dedicatedInfoNAS_r13.size};
        if (e->registeredMME_r13) leer_mme(e->registeredMME_r13, &m->mme);
      }
    } else if (u->message.choice.c1.present == UL_DCCH_MessageType_NB__c1_PR_ulInformationTransfer_r13) {
      const ULInformationTransfer_NB_t *t = &u->message.choice.c1.choice.ulInformationTransfer_r13;
      if (t->criticalExtensions.present == ULInformationTransfer_NB__criticalExtensions_PR_ulInformationTransfer_r13) {
        const OCTET_STRING_t *nas = &t->criticalExtensions.choice.ulInformationTransfer_r13.dedicatedInfoNAS_r13;
        m->tipo = NB_RRC_UL_NAS;
        m->nas = (nb_rrc_nas_t){nas->buf, (uint32_t)nas->size};
      }
    }
  }
  *asn = u;
  return 0;
}

void nb_codec_soltar(void *asn)
{
  if (asn) ASN_STRUCT_FREE(asn_DEF_UL_DCCH_Message_NB, asn);
}

/* La búsqueda de la DCI y el RLC de aquí son los que usa el MAC (nb/mac, config_nb.c) */
size_t nb_codec_msg4(uint8_t *sdu, size_t max)
{
  struct SRB_ToAddMod_NB_r13__rlc_Config_r13 rlc = {.present = SRB_ToAddMod_NB_r13__rlc_Config_r13_PR_explicitValue};
  rlc.choice.explicitValue.present = RLC_Config_NB_r13_PR_am;
  rlc.choice.explicitValue.choice.am.ul_AM_RLC_r13.t_PollRetransmit_r13 = T_PollRetransmit_NB_r13_ms250;
  rlc.choice.explicitValue.choice.am.ul_AM_RLC_r13.maxRetxThreshold_r13 = UL_AM_RLC_NB_r13__maxRetxThreshold_r13_t8;
  struct SRB_ToAddMod_NB_r13__logicalChannelConfig_r13 canal = {.present = SRB_ToAddMod_NB_r13__logicalChannelConfig_r13_PR_defaultValue};
  SRB_ToAddMod_NB_r13_t srb1 = {.rlc_Config_r13 = &rlc, .logicalChannelConfig_r13 = &canal}, *uno[] = {&srb1};
  SRB_ToAddModList_NB_r13_t srbs = {.list = {.array = uno, .count = 1}};

  NPDCCH_ConfigDedicated_NB_r13_t npdcch = {
    .npdcch_NumRepetitions_r13 = NPDCCH_ConfigDedicated_NB_r13__npdcch_NumRepetitions_r13_r4,
    .npdcch_StartSF_USS_r13 = nb_ajustes()->uss_g8 ? NPDCCH_ConfigDedicated_NB_r13__npdcch_StartSF_USS_r13_v8
                                                   : NPDCCH_ConfigDedicated_NB_r13__npdcch_StartSF_USS_r13_v2,
    .npdcch_Offset_USS_r13 = NPDCCH_ConfigDedicated_NB_r13__npdcch_Offset_USS_r13_oneFourth};
  long repeticiones = ACK_NACK_NumRepetitions_NB_r13_r1, sin_saltos = NPUSCH_ConfigDedicated_NB_r13__groupHoppingDisabled_r13_true;
  BOOLEAN_t todos_los_simbolos = 1;
  NPUSCH_ConfigDedicated_NB_r13_t npusch = {.ack_NACK_NumRepetitions_r13 = &repeticiones, .npusch_AllSymbols_r13 = &todos_los_simbolos,
                                           .groupHoppingDisabled_r13 = &sin_saltos};
  UplinkPowerControlDedicated_NB_r13_t potencia = {.p0_UE_NPUSCH_r13 = 0};
  PhysicalConfigDedicated_NB_r13_t fisica = {.npdcch_ConfigDedicated_r13 = &npdcch, .npusch_ConfigDedicated_r13 = &npusch,
                                             .uplinkPowerControlDedicated_r13 = &potencia};

  long bsr = 2 /* pp8 */;
  struct MAC_MainConfig_NB_r13__ul_SCH_Config_r13 subida = {.periodicBSR_Timer_r13 = &bsr, .retxBSR_Timer_r13 = 6 /* infinity */};
  struct MAC_MainConfig_NB_r13__logicalChannelSR_Config_r13 sr = {.present = MAC_MainConfig_NB_r13__logicalChannelSR_Config_r13_PR_setup};
  sr.choice.setup.logicalChannelSR_ProhibitTimer_r13 = 3 /* pp128, 4,1 s: con menos, muchos a la vez llenan la celda (docs/mac.md) */;
  struct RadioResourceConfigDedicated_NB_r13__mac_MainConfig_r13 mac = {
    .present = RadioResourceConfigDedicated_NB_r13__mac_MainConfig_r13_PR_explicitValue_r13};
  mac.choice.explicitValue_r13.ul_SCH_Config_r13 = &subida;
  mac.choice.explicitValue_r13.logicalChannelSR_Config_r13 = &sr;
  mac.choice.explicitValue_r13.timeAlignmentTimerDedicated_r13 = TimeAlignmentTimer_infinity;

  DL_CCCH_Message_NB_t m;
  memset(&m, 0, sizeof(m));
  m.message.present = DL_CCCH_MessageType_NB_PR_c1;
  m.message.choice.c1.present = DL_CCCH_MessageType_NB__c1_PR_rrcConnectionSetup_r13;
  RRCConnectionSetup_NB_t *s = &m.message.choice.c1.choice.rrcConnectionSetup_r13;
  s->criticalExtensions.present = RRCConnectionSetup_NB__criticalExtensions_PR_c1;
  s->criticalExtensions.choice.c1.present = RRCConnectionSetup_NB__criticalExtensions__c1_PR_rrcConnectionSetup_r13;
  RadioResourceConfigDedicated_NB_r13_t *r = &s->criticalExtensions.choice.c1.choice.rrcConnectionSetup_r13.radioResourceConfigDedicated_r13;
  r->srb_ToAddModList_r13 = &srbs;
  r->mac_MainConfig_r13 = &mac;
  r->physicalConfigDedicated_r13 = &fisica;
  return codificar(&asn_DEF_DL_CCCH_Message_NB, &m, sdu, max);
}

size_t nb_codec_dl_nas(uint8_t *sdu, size_t max, uint8_t tx, nb_rrc_nas_t nas)
{
  if (!nas.p || !nas.n || nas.n > max) return 0;
  DL_DCCH_Message_NB_t m;
  memset(&m, 0, sizeof(m));
  m.message.present = DL_DCCH_MessageType_NB_PR_c1;
  m.message.choice.c1.present = DL_DCCH_MessageType_NB__c1_PR_dlInformationTransfer_r13;
  DLInformationTransfer_NB_t *d = &m.message.choice.c1.choice.dlInformationTransfer_r13;
  d->rrc_TransactionIdentifier = tx;
  d->criticalExtensions.present = DLInformationTransfer_NB__criticalExtensions_PR_c1;
  d->criticalExtensions.choice.c1.present = DLInformationTransfer_NB__criticalExtensions__c1_PR_dlInformationTransfer_r13;
  OCTET_STRING_t *o = &d->criticalExtensions.choice.c1.choice.dlInformationTransfer_r13.dedicatedInfoNAS_r13;
  o->buf = (uint8_t *)nas.p; /* solo se lee */
  o->size = (int)nas.n;
  return codificar(&asn_DEF_DL_DCCH_Message_NB, &m, sdu, max);
}

/* O29: causa «other», sin identidad para reanudar */
size_t nb_codec_liberacion(uint8_t *sdu, size_t max, uint8_t tx)
{
  DL_DCCH_Message_NB_t m;
  memset(&m, 0, sizeof(m));
  m.message.present = DL_DCCH_MessageType_NB_PR_c1;
  m.message.choice.c1.present = DL_DCCH_MessageType_NB__c1_PR_rrcConnectionRelease_r13;
  RRCConnectionRelease_NB_t *r = &m.message.choice.c1.choice.rrcConnectionRelease_r13;
  r->rrc_TransactionIdentifier = tx;
  r->criticalExtensions.present = RRCConnectionRelease_NB__criticalExtensions_PR_c1;
  r->criticalExtensions.choice.c1.present = RRCConnectionRelease_NB__criticalExtensions__c1_PR_rrcConnectionRelease_r13;
  r->criticalExtensions.choice.c1.choice.rrcConnectionRelease_r13.releaseCause_r13 = ReleaseCause_NB_r13_other;
  return codificar(&asn_DEF_DL_DCCH_Message_NB, &m, sdu, max);
}

size_t nb_codec_aviso(uint8_t *sdu, size_t max, const nb_mac_aviso_t *a, int n)
{
  PagingRecord_NB_r13_t uno[NB_CODEC_AVISOS], *todos[NB_CODEC_AVISOS];
  uint8_t id[NB_CODEC_AVISOS][5];
  PagingRecordList_NB_r13_t lista;
  PCCH_Message_NB_t m;
  if (n < 1 || n > NB_CODEC_AVISOS) return 0;
  memset(uno, 0, sizeof(uno));
  memset(&lista, 0, sizeof(lista));
  memset(&m, 0, sizeof(m));
  for (int k = 0; k < n; k++) {
    id[k][0] = a[k].mmec;
    for (int j = 0; j < 4; j++) id[k][1 + j] = (uint8_t)(a[k].m_tmsi >> (24 - 8 * j));
    PagingUE_Identity_t *u = &uno[k].ue_Identity_r13;
    u->present = PagingUE_Identity_PR_s_TMSI;
    u->choice.s_TMSI.mmec.buf = id[k];
    u->choice.s_TMSI.mmec.size = 1;
    u->choice.s_TMSI.m_TMSI.buf = id[k] + 1;
    u->choice.s_TMSI.m_TMSI.size = 4;
    todos[k] = &uno[k];
  }
  lista.list.array = todos;
  lista.list.count = n;
  m.message.present = PCCH_MessageType_NB_PR_c1;
  m.message.choice.c1.present = PCCH_MessageType_NB__c1_PR_paging_r13;
  m.message.choice.c1.choice.paging_r13.pagingRecordList_r13 = &lista;
  return codificar(&asn_DEF_PCCH_Message_NB, &m, sdu, max);
}
