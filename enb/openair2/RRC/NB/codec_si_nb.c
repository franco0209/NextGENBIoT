/* nextGeNBIot (2026): ver codec_si_nb.h */
#include "codec_si_nb.h"
#include "codec_asn.h"
#include "BCCH-BCH-Message-NB.h"
#include "BCCH-DL-SCH-Message-NB.h"

/* nb_config da posiciones de sus listas y aquí se usan como valores del ASN.1: el último de cada lista lo prueba */
#define ULTIMO(valor, posicion) _Static_assert((valor) == (posicion), #valor)
ULTIMO(RACH_Info_NB_r13__ra_ResponseWindowSize_r13_pp10, 7);
ULTIMO(RACH_Info_NB_r13__mac_ContentionResolutionTimer_r13_pp64, 7);
ULTIMO(PowerRampingParameters__powerRampingStep_dB6, 3);
ULTIMO(PowerRampingParameters__preambleInitialReceivedTargetPower_dBm_90, 15);
ULTIMO(PreambleTransMax_n200, 10);
ULTIMO(BCCH_Config_NB_r13__modificationPeriodCoeff_r13_n128, 3);
ULTIMO(PCCH_Config_NB_r13__defaultPagingCycle_r13_rf1024, 3);
ULTIMO(PCCH_Config_NB_r13__npdcch_NumRepetitionPaging_r13_r8, 3);
ULTIMO(NPRACH_ConfigSIB_NB_r13__nprach_CP_Length_r13_us266dot7, 1);
ULTIMO(NPRACH_Parameters_NB_r13__nprach_Periodicity_r13_ms2560, 7);
ULTIMO(NPRACH_Parameters_NB_r13__nprach_StartTime_r13_ms1024, 7);
ULTIMO(NPRACH_Parameters_NB_r13__nprach_SubcarrierOffset_r13_n2, 4);
ULTIMO(NPRACH_Parameters_NB_r13__nprach_SubcarrierOffset_r13_n34, 6);
ULTIMO(NPRACH_Parameters_NB_r13__nprach_NumSubcarriers_r13_n48, 3);
ULTIMO(NPRACH_Parameters_NB_r13__nprach_SubcarrierMSG3_RangeStart_r13_one, 3);
ULTIMO(NPRACH_Parameters_NB_r13__maxNumPreambleAttemptCE_r13_n10, 6);
ULTIMO(NPRACH_Parameters_NB_r13__npdcch_NumRepetitions_RA_r13_r2048, 11);
ULTIMO(NPRACH_Parameters_NB_r13__npdcch_StartSF_CSS_RA_r13_v64, 7);
ULTIMO(NPRACH_Parameters_NB_r13__npdcch_Offset_RA_r13_threeEighth, 3);
ULTIMO(UplinkPowerControlCommon_NB_r13__alpha_r13_al1, 7);
ULTIMO(UE_TimersAndConstants_NB_r13__t300_r13_ms60000, 7);
ULTIMO(UE_TimersAndConstants_NB_r13__t301_r13_ms60000, 7);
ULTIMO(UE_TimersAndConstants_NB_r13__t310_r13_ms8000, 6);
ULTIMO(UE_TimersAndConstants_NB_r13__t311_r13_ms30000, 6);
ULTIMO(UE_TimersAndConstants_NB_r13__n310_r13_n20, 7);
ULTIMO(UE_TimersAndConstants_NB_r13__n311_r13_n10, 7);

enum { INBAND = 0, GUARDBAND = 2 };          /* nb_ajustes_t.opmode; el otro es standalone */

/* Una lista del ASN.1 con lo que hay en un vector de punteros */
#define LISTA(v, n) {.list = {.array = (v), .count = (n)}}

size_t nb_codec_mib(uint8_t *pdu, size_t max, const nb_ajustes_t *a, uint32_t trama, uint32_t hipertrama)
{
  uint8_t sfn = (uint8_t)(trama >> 2 & 0xF0), hsfn = (uint8_t)(hipertrama << 6), ceros[2] = {0};   /* 4 bits altos y 2 bajos */
  BCCH_BCH_Message_NB_t m = {.message = {
    .systemFrameNumber_MSB_r13 = {.buf = &sfn, .size = 1, .bits_unused = 4},
    .hyperSFN_LSB_r13 = {.buf = &hsfn, .size = 1, .bits_unused = 6},
    .schedulingInfoSIB1_r13 = NB_SI_SIB1,
    .spare = {.buf = ceros, .size = 2, .bits_unused = 5}}};
  struct MasterInformationBlock_NB__operationModeInfo_r13 *modo = &m.message.operationModeInfo_r13;
  if (a->opmode == INBAND) {
    modo->present = MasterInformationBlock_NB__operationModeInfo_r13_PR_inband_SamePCI_r13;
    modo->choice.inband_SamePCI_r13.eutra_CRS_SequenceInfo_r13 = 26;   /* TS 36.213, tabla 16.0-1: PRB 22 de 25, el único ancla */
  } else if (a->opmode == GUARDBAND) {
    modo->present = MasterInformationBlock_NB__operationModeInfo_r13_PR_guardband_r13;
    modo->choice.guardband_r13.rasterOffset_r13 = ChannelRasterOffset_NB_r13_khz7dot5;
    modo->choice.guardband_r13.spare = (BIT_STRING_t){.buf = ceros, .size = 1, .bits_unused = 5};
  } else {
    modo->present = MasterInformationBlock_NB__operationModeInfo_r13_PR_standalone_r13;
    modo->choice.standalone_r13.spare = (BIT_STRING_t){.buf = ceros, .size = 1, .bits_unused = 3};
  }
  return codificar(&asn_DEF_BCCH_BCH_Message_NB, &m, pdu, max);
}

size_t nb_codec_sib1(uint8_t *pdu, size_t max, const nb_config_t *c, const nb_ajustes_t *a, uint32_t hipertrama)
{
  uint8_t hsfn = (uint8_t)(hipertrama >> 2), tac[2] = {(uint8_t)(c->tac >> 8), (uint8_t)c->tac};
  uint8_t celda[4] = {(uint8_t)(c->eNB_ID >> 20), (uint8_t)(c->eNB_ID >> 12), (uint8_t)(c->eNB_ID >> 4), (uint8_t)(c->eNB_ID << 4)};

  MCC_MNC_Digit_t cifra[6], *mcc[3], *mnc[3];
  for (int k = 2, v = c->mcc; k >= 0; k--, v /= 10) cifra[k] = v % 10, mcc[k] = &cifra[k];
  for (int k = c->mnc_cifras - 1, v = c->mnc; k >= 0; k--, v /= 10) cifra[3 + k] = v % 10, mnc[k] = &cifra[3 + k];
  MCC_t pais = LISTA(mcc, 3);
  PLMN_IdentityInfo_NB_r13_t red = {
    .plmn_Identity_r13 = {.mcc = &pais, .mnc = LISTA(mnc, c->mnc_cifras)},
    .cellReservedForOperatorUse_r13 = PLMN_IdentityInfo_NB_r13__cellReservedForOperatorUse_r13_notReserved}, *redes[] = {&red};

  SIB_Type_NB_r13_t sib3 = SIB_Type_NB_r13_sibType3_NB_r13, *sibs[] = {&sib3};   /* el SIB2 va siempre en el primero y no se lista */
  SchedulingInfo_NB_r13_t si = {
    .si_Periodicity_r13 = SchedulingInfo_NB_r13__si_Periodicity_r13_rf64,
    .si_RepetitionPattern_r13 = SchedulingInfo_NB_r13__si_RepetitionPattern_r13_every4thRF,
    .sib_MappingInfo_r13 = LISTA(sibs, 1),
    .si_TB_r13 = SchedulingInfo_NB_r13__si_TB_r13_b680}, *todos[] = {&si};

  P_Max_t potencia = 23;                                                      /* dBm */
  long desfase = NB_SI_DESFASE, control_lte = 2;                              /* símbolos del PDCCH de LTE: solo in-band */
  BCCH_DL_SCH_Message_NB_t m = {.message = {.present = BCCH_DL_SCH_MessageType_NB_PR_c1}};
  m.message.choice.c1.present = BCCH_DL_SCH_MessageType_NB__c1_PR_systemInformationBlockType1_r13;
  m.message.choice.c1.choice.systemInformationBlockType1_r13 = (SystemInformationBlockType1_NB_t){
    .hyperSFN_MSB_r13 = {.buf = &hsfn, .size = 1},
    .cellAccessRelatedInfo_r13 = {
      .plmn_IdentityList_r13 = LISTA(redes, 1),
      .trackingAreaCode_r13 = {.buf = tac, .size = 2},
      .cellIdentity_r13 = {.buf = celda, .size = 4, .bits_unused = 4},
      .cellBarred_r13 = SystemInformationBlockType1_NB__cellAccessRelatedInfo_r13__cellBarred_r13_notBarred,
      .intraFreqReselection_r13 = SystemInformationBlockType1_NB__cellAccessRelatedInfo_r13__intraFreqReselection_r13_allowed},
    .cellSelectionInfo_r13 = {.q_RxLevMin_r13 = -70, .q_QualMin_r13 = -34},   /* -140 dBm y -34 dB: los mínimos */
    .p_Max_r13 = &potencia,
    .freqBandIndicator_r13 = c->eutra_band,
    .eutraControlRegionSize_r13 = a->opmode == INBAND ? &control_lte : NULL,
    .schedulingInfoList_r13 = LISTA(todos, 1),
    .si_WindowLength_r13 = SystemInformationBlockType1_NB__si_WindowLength_r13_ms160,
    .si_RadioFrameOffset_r13 = &desfase};
  return codificar(&asn_DEF_BCCH_DL_SCH_Message_NB, &m, pdu, max);
}

size_t nb_codec_sib23(uint8_t *pdu, size_t max, const nb_config_t *c, const nb_ajustes_t *a)
{
  typedef struct SystemInformation_NB_r13_IEs__sib_TypeAndInfo_r13__Member parte_t;
  /* Sin umbrales de RSRP hay un solo nivel de cobertura, así que las tres listas por nivel llevan una entrada (TS 36.331) */
  RACH_Info_NB_r13_t acceso = {.ra_ResponseWindowSize_r13 = c->sib.rach_raResponseWindowSize,
                               .mac_ContentionResolutionTimer_r13 = c->sib.rach_macContentionResolutionTimer}, *accesos[] = {&acceso};
  NPRACH_Parameters_NB_r13_t preambulo = {
    .nprach_Periodicity_r13 = c->sib.nprach_Periodicity,
    .nprach_StartTime_r13 = c->sib.nprach_StartTime,
    .nprach_SubcarrierOffset_r13 = c->sib.nprach_SubcarrierOffset,
    .nprach_NumSubcarriers_r13 = c->sib.nprach_NumSubcarriers,
    .nprach_SubcarrierMSG3_RangeStart_r13 = c->sib.nprach_SubcarrierMSG3_RangeStart,
    .maxNumPreambleAttemptCE_r13 = c->sib.maxNumPreambleAttemptCE,
    .numRepetitionsPerPreambleAttempt_r13 = NPRACH_Parameters_NB_r13__numRepetitionsPerPreambleAttempt_r13_n1,   /* las que se escuchan (O10) */
    .npdcch_NumRepetitions_RA_r13 = c->sib.npdcch_NumRepetitions_RA,
    .npdcch_StartSF_CSS_RA_r13 = c->sib.npdcch_StartSF_CSS_RA,
    .npdcch_Offset_RA_r13 = c->sib.npdcch_Offset_RA}, *preambulos[] = {&preambulo};
  ACK_NACK_NumRepetitions_NB_r13_t confirma = ACK_NACK_NumRepetitions_NB_r13_r1, *confirman[] = {&confirma};           /* ídem (O54) */
  struct NPUSCH_ConfigCommon_NB_r13__dmrs_Config_r13 dmrs = {.threeTone_CyclicShift_r13 = c->sib.npusch_threeTone_CyclicShift,
                                                             .sixTone_CyclicShift_r13 = c->sib.npusch_sixTone_CyclicShift};

  parte_t sib2 = {.present = SystemInformation_NB_r13_IEs__sib_TypeAndInfo_r13__Member_PR_sib2_r13};
  sib2.choice.sib2_r13 = (SystemInformationBlockType2_NB_r13_t){
    .radioResourceConfigCommon_r13 = {
      .rach_ConfigCommon_r13 = {
        .preambleTransMax_CE_r13 = c->sib.rach_preambleTransMax_CE,
        .powerRampingParameters_r13 = {.powerRampingStep = c->sib.rach_powerRampingStep,
                                       .preambleInitialReceivedTargetPower = c->sib.rach_preambleInitialReceivedTargetPower},
        .rach_InfoList_r13 = LISTA(accesos, 1)},
      .bcch_Config_r13 = {.modificationPeriodCoeff_r13 = c->sib.bcch_modificationPeriodCoeff},
      .pcch_Config_r13 = {.defaultPagingCycle_r13 = c->sib.pcch_defaultPagingCycle,
                          .nB_r13 = PCCH_Config_NB_r13__nB_r13_oneT,          /* con esto coloca el MAC los avisos */
                          .npdcch_NumRepetitionPaging_r13 = a->paging == 8 ? 3 : a->paging / 2},   /* r1, r2, r4, r8 */
      .nprach_Config_r13 = {.nprach_CP_Length_r13 = c->sib.nprach_CP_Length, .nprach_ParametersList_r13 = LISTA(preambulos, 1)},
      .npdsch_ConfigCommon_r13 = {.nrs_Power_r13 = c->sib.npdsch_nrs_Power},
      .npusch_ConfigCommon_r13 = {
        .ack_NACK_NumRepetitions_Msg4_r13 = LISTA(confirman, 1),
        .dmrs_Config_r13 = &dmrs,
        .ul_ReferenceSignalsNPUSCH_r13 = {.groupHoppingEnabled_r13 = c->sib.npusch_groupHoppingEnabled,
                                          .groupAssignmentNPUSCH_r13 = c->sib.npusch_groupAssignment}},
      .uplinkPowerControlCommon_r13 = {.p0_NominalNPUSCH_r13 = c->sib.npusch_p0_Nominal, .alpha_r13 = c->sib.npusch_alpha,
                                       .deltaPreambleMsg3_r13 = c->sib.deltaPreambleMsg3}},
    .ue_TimersAndConstants_r13 = {.t300_r13 = c->sib.t300, .t301_r13 = c->sib.t301, .t310_r13 = c->sib.t310,
                                  .n310_r13 = c->sib.n310, .t311_r13 = c->sib.t311, .n311_r13 = c->sib.n311},
    .freqInfo_r13 = {.additionalSpectrumEmission_r13 = 1},
    .timeAlignmentTimerCommon_r13 = TimeAlignmentTimer_infinity};

  Q_QualMin_r9_t calidad = -34;
  parte_t sib3 = {.present = SystemInformation_NB_r13_IEs__sib_TypeAndInfo_r13__Member_PR_sib3_r13};
  sib3.choice.sib3_r13 = (SystemInformationBlockType3_NB_r13_t){
    .cellReselectionInfoCommon_r13 = {.q_Hyst_r13 = SystemInformationBlockType3_NB_r13__cellReselectionInfoCommon_r13__q_Hyst_r13_dB4},
    .cellReselectionServingFreqInfo_r13 = {.s_NonIntraSearch_r13 = 0},
    .intraFreqCellReselectionInfo_r13 = {.q_RxLevMin_r13 = -70, .q_QualMin_r13 = &calidad, .s_IntraSearchP_r13 = 31,
                                         .t_Reselection_r13 = 1}};

  parte_t *partes[] = {&sib2, &sib3};
  BCCH_DL_SCH_Message_NB_t m = {.message = {.present = BCCH_DL_SCH_MessageType_NB_PR_c1}};
  m.message.choice.c1.present = BCCH_DL_SCH_MessageType_NB__c1_PR_systemInformation_r13;
  SystemInformation_NB_t *s = &m.message.choice.c1.choice.systemInformation_r13;
  s->criticalExtensions.present = SystemInformation_NB__criticalExtensions_PR_systemInformation_r13;
  s->criticalExtensions.choice.systemInformation_r13.sib_TypeAndInfo_r13 =
      (struct SystemInformation_NB_r13_IEs__sib_TypeAndInfo_r13)LISTA(partes, 2);
  return codificar(&asn_DEF_BCCH_DL_SCH_Message_NB, &m, pdu, max);
}
