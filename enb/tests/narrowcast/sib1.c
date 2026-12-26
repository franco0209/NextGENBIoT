/* nextGeNBIot: la información de sistema, sin arrancar el eNB. Codifica el MIB-NB, el SIB1-NB y el SIB2/3-NB, los descodifica y
 * comprueba cada campo contra la configuración: la de campo, los bordes y 20 000 al azar. */
#undef NDEBUG
#include <assert.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "nb_registro.h"
#include "RRC/NB/codec_si_nb.h"
#include "RRC/NB/si_nb.h"
#include "BCCH-BCH-Message-NB.h"
#include "BCCH-DL-SCH-Message-NB.h"
#include <per_decoder.h>

nb_config_t nb_config_vigente;
void nb_registrar(nb_log_capa_t capa, int nivel, const char *archivo, int linea, const char *funcion, const char *format, ...)
{
  va_list args;
  va_start(args, format);
  vprintf(format, args);
  va_end(args);
}

/* Los n primeros bits */
static unsigned bits(const BIT_STRING_t *b, int n)
{
  unsigned v = 0;
  assert(b->size * 8 - b->bits_unused == n);
  for (int k = 0; k < n; k++) v = v << 1 | (b->buf[k / 8] >> (7 - k % 8) & 1);
  return v;
}

static void *leer(asn_TYPE_descriptor_t *tipo, const uint8_t *pdu, size_t n, size_t cabe)
{
  void *m = NULL;
  assert(n && n <= cabe);
  const asn_dec_rval_t r = uper_decode_complete(NULL, tipo, &m, pdu, n);
  assert(r.code == RC_OK && r.consumed == n);
  for (size_t k = n; k < cabe; k++) assert(!pdu[k]);         /* O8 */
  return m;
}

static void mib(const nb_ajustes_t *a, unsigned trama, unsigned hipertrama)
{
  uint8_t pdu[NB_SI_MIB_BYTES];
  const size_t n = nb_codec_mib(pdu, sizeof pdu, a, trama, hipertrama);
  assert(n == NB_SI_MIB_BYTES);
  BCCH_BCH_Message_NB_t *m = leer(&asn_DEF_BCCH_BCH_Message_NB, pdu, n, sizeof pdu);
  assert(bits(&m->message.systemFrameNumber_MSB_r13, 4) == trama / 64 && bits(&m->message.hyperSFN_LSB_r13, 2) == hipertrama % 4);
  assert(m->message.schedulingInfoSIB1_r13 == NB_SI_SIB1 && !m->message.systemInfoValueTag_r13 && !m->message.ab_Enabled_r13);
  const struct MasterInformationBlock_NB__operationModeInfo_r13 *o = &m->message.operationModeInfo_r13;
  assert(o->present == (a->opmode == 0   ? MasterInformationBlock_NB__operationModeInfo_r13_PR_inband_SamePCI_r13
                        : a->opmode == 2 ? MasterInformationBlock_NB__operationModeInfo_r13_PR_guardband_r13
                                         : MasterInformationBlock_NB__operationModeInfo_r13_PR_standalone_r13));
  assert(a->opmode != 0 || o->choice.inband_SamePCI_r13.eutra_CRS_SequenceInfo_r13 == 26);
  ASN_STRUCT_FREE(asn_DEF_BCCH_BCH_Message_NB, m);
}

static void sib1(const nb_config_t *c, const nb_ajustes_t *a, unsigned hipertrama)
{
  uint8_t pdu[NB_SI_BYTES];
  const size_t n = nb_codec_sib1(pdu, sizeof pdu, c, a, hipertrama);
  BCCH_DL_SCH_Message_NB_t *m = leer(&asn_DEF_BCCH_DL_SCH_Message_NB, pdu, n, sizeof pdu);
  assert(m->message.present == BCCH_DL_SCH_MessageType_NB_PR_c1 &&
         m->message.choice.c1.present == BCCH_DL_SCH_MessageType_NB__c1_PR_systemInformationBlockType1_r13);
  const SystemInformationBlockType1_NB_t *s = &m->message.choice.c1.choice.systemInformationBlockType1_r13;
  assert(bits(&s->hyperSFN_MSB_r13, 8) == hipertrama / 4 && s->freqBandIndicator_r13 == c->eutra_band);
  assert(bits(&s->cellAccessRelatedInfo_r13.trackingAreaCode_r13, 16) == c->tac);
  assert(bits(&s->cellAccessRelatedInfo_r13.cellIdentity_r13, 28) == c->eNB_ID);
  assert(s->cellAccessRelatedInfo_r13.cellBarred_r13 == SystemInformationBlockType1_NB__cellAccessRelatedInfo_r13__cellBarred_r13_notBarred);
  assert(s->cellAccessRelatedInfo_r13.plmn_IdentityList_r13.list.count == 1);
  const PLMN_Identity_t *red = &s->cellAccessRelatedInfo_r13.plmn_IdentityList_r13.list.array[0]->plmn_Identity_r13;
  int mcc = 0, mnc = 0;
  assert(red->mcc && red->mcc->list.count == 3 && red->mnc.list.count == c->mnc_cifras);
  for (int k = 0; k < 3; k++) mcc = mcc * 10 + *red->mcc->list.array[k];
  for (int k = 0; k < c->mnc_cifras; k++) mnc = mnc * 10 + *red->mnc.list.array[k];
  assert(mcc == c->mcc && mnc == c->mnc);
  assert(*s->p_Max_r13 == 23 && s->cellSelectionInfo_r13.q_RxLevMin_r13 == -70 && s->cellSelectionInfo_r13.q_QualMin_r13 == -34);
  assert(a->opmode == 0 ? *s->eutraControlRegionSize_r13 == 2 : !s->eutraControlRegionSize_r13);

  /* lo que el MAC da por anunciado */
  static const int periodo[] = {64, 128, 256, 512, 1024, 2048, 4096}, cada[] = {2, 4, 8, 16}, bytes[] = {56, 120, 208, 256, 328, 440, 552, 680};
  static const int ventana[] = {160, 320, 480, 640, 960, 1280, 1600};
  assert(s->schedulingInfoList_r13.list.count == 1);
  const SchedulingInfo_NB_r13_t *i = s->schedulingInfoList_r13.list.array[0];
  assert(periodo[i->si_Periodicity_r13] * 10 == NB_SI_PERIODO && cada[i->si_RepetitionPattern_r13] == NB_SI_CADA);
  assert(bytes[i->si_TB_r13] == 8 * NB_SI_BYTES && ventana[s->si_WindowLength_r13] == NB_SI_VENTANA && *s->si_RadioFrameOffset_r13 == NB_SI_DESFASE);
  assert(i->sib_MappingInfo_r13.list.count == 1 && *i->sib_MappingInfo_r13.list.array[0] == SIB_Type_NB_r13_sibType3_NB_r13);
  ASN_STRUCT_FREE(asn_DEF_BCCH_DL_SCH_Message_NB, m);
}

static void sib23(const nb_config_t *c, const nb_ajustes_t *a)
{
  uint8_t pdu[NB_SI_BYTES];
  const size_t n = nb_codec_sib23(pdu, sizeof pdu, c, a);
  BCCH_DL_SCH_Message_NB_t *m = leer(&asn_DEF_BCCH_DL_SCH_Message_NB, pdu, n, sizeof pdu);
  assert(m->message.present == BCCH_DL_SCH_MessageType_NB_PR_c1 &&
         m->message.choice.c1.present == BCCH_DL_SCH_MessageType_NB__c1_PR_systemInformation_r13);
  const SystemInformation_NB_t *si = &m->message.choice.c1.choice.systemInformation_r13;
  assert(si->criticalExtensions.present == SystemInformation_NB__criticalExtensions_PR_systemInformation_r13);
  const SystemInformation_NB_r13_IEs_t *e = &si->criticalExtensions.choice.systemInformation_r13;
  assert(e->sib_TypeAndInfo_r13.list.count == 2);
  assert(e->sib_TypeAndInfo_r13.list.array[0]->present == SystemInformation_NB_r13_IEs__sib_TypeAndInfo_r13__Member_PR_sib2_r13);
  assert(e->sib_TypeAndInfo_r13.list.array[1]->present == SystemInformation_NB_r13_IEs__sib_TypeAndInfo_r13__Member_PR_sib3_r13);
  const SystemInformationBlockType2_NB_r13_t *s2 = &e->sib_TypeAndInfo_r13.list.array[0]->choice.sib2_r13;
  const RadioResourceConfigCommonSIB_NB_r13_t *r = &s2->radioResourceConfigCommon_r13;
#define ES(donde, campo) assert((donde) == c->sib.campo)
  ES(r->rach_ConfigCommon_r13.preambleTransMax_CE_r13, rach_preambleTransMax_CE);
  ES(r->rach_ConfigCommon_r13.powerRampingParameters_r13.powerRampingStep, rach_powerRampingStep);
  ES(r->rach_ConfigCommon_r13.powerRampingParameters_r13.preambleInitialReceivedTargetPower, rach_preambleInitialReceivedTargetPower);
  assert(r->rach_ConfigCommon_r13.rach_InfoList_r13.list.count == 1 && !r->rach_ConfigCommon_r13.connEstFailOffset_r13);
  ES(r->rach_ConfigCommon_r13.rach_InfoList_r13.list.array[0]->ra_ResponseWindowSize_r13, rach_raResponseWindowSize);
  ES(r->rach_ConfigCommon_r13.rach_InfoList_r13.list.array[0]->mac_ContentionResolutionTimer_r13, rach_macContentionResolutionTimer);
  ES(r->bcch_Config_r13.modificationPeriodCoeff_r13, bcch_modificationPeriodCoeff);
  ES(r->pcch_Config_r13.defaultPagingCycle_r13, pcch_defaultPagingCycle);
  assert(r->pcch_Config_r13.nB_r13 == PCCH_Config_NB_r13__nB_r13_oneT);
  assert(1 << r->pcch_Config_r13.npdcch_NumRepetitionPaging_r13 == (a->paging ? a->paging : 1));
  ES(r->nprach_Config_r13.nprach_CP_Length_r13, nprach_CP_Length);
  assert(!r->nprach_Config_r13.rsrp_ThresholdsPrachInfoList_r13 && r->nprach_Config_r13.nprach_ParametersList_r13.list.count == 1);
  const NPRACH_Parameters_NB_r13_t *p = r->nprach_Config_r13.nprach_ParametersList_r13.list.array[0];
  ES(p->nprach_Periodicity_r13, nprach_Periodicity);
  ES(p->nprach_StartTime_r13, nprach_StartTime);
  ES(p->nprach_SubcarrierOffset_r13, nprach_SubcarrierOffset);
  ES(p->nprach_NumSubcarriers_r13, nprach_NumSubcarriers);
  ES(p->nprach_SubcarrierMSG3_RangeStart_r13, nprach_SubcarrierMSG3_RangeStart);
  ES(p->maxNumPreambleAttemptCE_r13, maxNumPreambleAttemptCE);
  assert(p->numRepetitionsPerPreambleAttempt_r13 == NPRACH_Parameters_NB_r13__numRepetitionsPerPreambleAttempt_r13_n1);
  ES(p->npdcch_NumRepetitions_RA_r13, npdcch_NumRepetitions_RA);
  ES(p->npdcch_StartSF_CSS_RA_r13, npdcch_StartSF_CSS_RA);
  ES(p->npdcch_Offset_RA_r13, npdcch_Offset_RA);
  ES(r->npdsch_ConfigCommon_r13.nrs_Power_r13, npdsch_nrs_Power);
  const NPUSCH_ConfigCommon_NB_r13_t *u = &r->npusch_ConfigCommon_r13;
  assert(u->ack_NACK_NumRepetitions_Msg4_r13.list.count == 1 && *u->ack_NACK_NumRepetitions_Msg4_r13.list.array[0] == ACK_NACK_NumRepetitions_NB_r13_r1);
  assert(!u->srs_SubframeConfig_r13 && u->dmrs_Config_r13 && !u->dmrs_Config_r13->threeTone_BaseSequence_r13 &&
         !u->dmrs_Config_r13->sixTone_BaseSequence_r13 && !u->dmrs_Config_r13->twelveTone_BaseSequence_r13);
  ES(u->dmrs_Config_r13->threeTone_CyclicShift_r13, npusch_threeTone_CyclicShift);
  ES(u->dmrs_Config_r13->sixTone_CyclicShift_r13, npusch_sixTone_CyclicShift);
  ES(!!u->ul_ReferenceSignalsNPUSCH_r13.groupHoppingEnabled_r13, npusch_groupHoppingEnabled);
  ES(u->ul_ReferenceSignalsNPUSCH_r13.groupAssignmentNPUSCH_r13, npusch_groupAssignment);
  ES(r->uplinkPowerControlCommon_r13.p0_NominalNPUSCH_r13, npusch_p0_Nominal);
  ES(r->uplinkPowerControlCommon_r13.alpha_r13, npusch_alpha);
  ES(r->uplinkPowerControlCommon_r13.deltaPreambleMsg3_r13, deltaPreambleMsg3);
  assert(!r->dl_Gap_r13 && !s2->freqInfo_r13.ul_CarrierFreq_r13 && s2->freqInfo_r13.additionalSpectrumEmission_r13 == 1);
  ES(s2->ue_TimersAndConstants_r13.t300_r13, t300);
  ES(s2->ue_TimersAndConstants_r13.t301_r13, t301);
  ES(s2->ue_TimersAndConstants_r13.t310_r13, t310);
  ES(s2->ue_TimersAndConstants_r13.t311_r13, t311);
  ES(s2->ue_TimersAndConstants_r13.n310_r13, n310);
  ES(s2->ue_TimersAndConstants_r13.n311_r13, n311);
  assert(s2->timeAlignmentTimerCommon_r13 == TimeAlignmentTimer_infinity);
  const SystemInformationBlockType3_NB_r13_t *s3 = &e->sib_TypeAndInfo_r13.list.array[1]->choice.sib3_r13;
  assert(s3->intraFreqCellReselectionInfo_r13.q_RxLevMin_r13 == -70 && *s3->intraFreqCellReselectionInfo_r13.q_QualMin_r13 == -34);
  assert(s3->intraFreqCellReselectionInfo_r13.s_IntraSearchP_r13 == 31 && s3->intraFreqCellReselectionInfo_r13.t_Reselection_r13 == 1);
  ASN_STRUCT_FREE(asn_DEF_BCCH_DL_SCH_Message_NB, m);
}

/* La de campo (config/enb.fix21.conf.tmpl), que salió al aire el 16-12-2026 */
static nb_config_t de_campo(void)
{
  return (nb_config_t){.eNB_ID = 0xe00, .tac = 1, .mcc = 999, .mnc = 70, .mnc_cifras = 2, .eutra_band = 8, .N_RB_DL = 25,
    .sib = {.rach_macContentionResolutionTimer = 3, .rach_powerRampingStep = 1, .rach_preambleInitialReceivedTargetPower = 10,
            .rach_preambleTransMax_CE = 6, .pcch_defaultPagingCycle = 1, .nprach_Periodicity = 4, .nprach_SubcarrierMSG3_RangeStart = 3,
            .maxNumPreambleAttemptCE = 6, .npdcch_NumRepetitions_RA = 4, .npdcch_StartSF_CSS_RA = 4, .npusch_p0_Nominal = -82,
            .npusch_alpha = 7, .deltaPreambleMsg3 = 6, .t300 = 5, .t310 = 3, .t311 = 3, .n310 = 7}};
}

static int azar(int de, int a) { return de + rand() % (a - de + 1); }

/* Todos los campos entre su mínimo y su máximo; borde: solo uno de los dos */
static nb_config_t cualquiera(int borde)
{
#define ENTRE(de, a) (borde ? (rand() & 1 ? (de) : (a)) : azar(de, a))
  nb_config_t c = {.eNB_ID = (uint32_t)ENTRE(0, 0xfffff), .tac = (uint16_t)ENTRE(0, 65535), .mcc = (uint16_t)ENTRE(0, 999), .eutra_band = ENTRE(1, 85)};
  c.mnc_cifras = (uint8_t)ENTRE(2, 3);
  c.mnc = (uint16_t)ENTRE(0, c.mnc_cifras == 2 ? 99 : 999);
  c.sib.rach_raResponseWindowSize = ENTRE(0, 7);
  c.sib.rach_macContentionResolutionTimer = ENTRE(0, 7);
  c.sib.rach_powerRampingStep = ENTRE(0, 3);
  c.sib.rach_preambleInitialReceivedTargetPower = ENTRE(0, 15);
  c.sib.rach_preambleTransMax_CE = ENTRE(0, 10);
  c.sib.bcch_modificationPeriodCoeff = ENTRE(0, 3);
  c.sib.pcch_defaultPagingCycle = ENTRE(0, 3);
  c.sib.nprach_CP_Length = ENTRE(0, 1);
  c.sib.nprach_Periodicity = ENTRE(0, 7);
  c.sib.nprach_StartTime = ENTRE(0, 7);
  c.sib.nprach_SubcarrierOffset = ENTRE(0, 6);
  c.sib.nprach_NumSubcarriers = ENTRE(0, 3);
  c.sib.nprach_SubcarrierMSG3_RangeStart = ENTRE(0, 3);
  c.sib.maxNumPreambleAttemptCE = ENTRE(0, 6);
  c.sib.npdcch_NumRepetitions_RA = ENTRE(0, 11);
  c.sib.npdcch_StartSF_CSS_RA = ENTRE(0, 7);
  c.sib.npdcch_Offset_RA = ENTRE(0, 3);
  c.sib.npdsch_nrs_Power = ENTRE(-60, 50);
  c.sib.npusch_threeTone_CyclicShift = ENTRE(0, 2);
  c.sib.npusch_sixTone_CyclicShift = ENTRE(0, 3);
  c.sib.npusch_groupHoppingEnabled = ENTRE(0, 1);
  c.sib.npusch_groupAssignment = ENTRE(0, 29);
  c.sib.npusch_p0_Nominal = ENTRE(-126, 24);
  c.sib.npusch_alpha = ENTRE(0, 7);
  c.sib.deltaPreambleMsg3 = ENTRE(-1, 6);
  c.sib.t300 = ENTRE(0, 7);
  c.sib.t301 = ENTRE(0, 7);
  c.sib.t310 = ENTRE(0, 6);
  c.sib.t311 = ENTRE(0, 6);
  c.sib.n310 = ENTRE(0, 7);
  c.sib.n311 = ENTRE(0, 7);
  return c;
}

/* Byte a byte lo que codificaba OAI, de donde salieron estas tres líneas */
static void como_en_campo(void)
{
  static const char *const oai[3] = {"0280c00000", "608000ccc9c200020001c01000d41c042380", "00400334062401003c120f100000b3f50fb00710404003e4"};
  nb_config_vigente = de_campo();
  nb_si_iniciar();
  const uint8_t *pdu[3] = {nb_si_mib(0, 0), nb_si_sib1(0), nb_si_sib23()};
  for (int k = 0; k < 3; k++) {
    char hex[2 * NB_SI_BYTES + 1];
    const int n = (int)strlen(oai[k]) / 2;
    for (int i = 0; i < n; i++) sprintf(hex + 2 * i, "%02x", pdu[k][i]);
    assert(!strcmp(hex, oai[k]));
    for (int i = n; i < (k ? NB_SI_BYTES : NB_SI_MIB_BYTES); i++) assert(!pdu[k][i]);
  }
}

/* El hilo de radio pide en cada subtrama: el mensaje cambia cuando toca, y solo entonces */
static void con_el_tiempo(void)
{
  uint8_t antes[NB_SI_BYTES], ahora[NB_SI_BYTES];
  for (unsigned h = 0; h < 1032; h++)
    for (unsigned t = 0; t < 1024; t += 16) {
      const unsigned hh = h % 1024;
      assert(nb_codec_mib(ahora, NB_SI_MIB_BYTES, nb_ajustes(), t, hh) && !memcmp(ahora, nb_si_mib(t, hh), NB_SI_MIB_BYTES));
      if (t) assert(!memcmp(antes, nb_si_sib1(hh), sizeof antes));
      else assert(nb_codec_sib1(antes, sizeof antes, nb_config(), nb_ajustes(), hh) && !memcmp(antes, nb_si_sib1(hh), sizeof antes));
    }
}

int main(void)
{
  como_en_campo();
  con_el_tiempo();
  static const int modos[] = {0, 2, 3}, avisos[] = {0, 1, 2, 4, 8};
  for (int k = 0; k < 20000; k++) {
    const nb_config_t c = k ? cualquiera(k % 4 == 0) : de_campo();
    const nb_ajustes_t a = {.opmode = modos[k % 3], .paging = avisos[k % 5]};
    const unsigned hipertrama = (unsigned)azar(0, 1023);
    mib(&a, (unsigned)azar(0, 1023), hipertrama);
    sib1(&c, &a, hipertrama);
    sib23(&c, &a);
  }
  puts("MIB-NB, SIB1-NB y SIB2/3-NB: bien");
  return 0;
}
