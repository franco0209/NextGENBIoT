/* Configuración del MAC y de la capa física con la información de sistema del RRC (nextGeNBIot, 2026).
 * Las bandas y las órdenes a la PHY vienen de config_NB_IoT.c de OAI develop-nb-iot (NTUST BMW Lab., 2019), modificado por
 * Narrowcast-NB y nextGeNBIot. Licencia pública de OAI 1.0 (LICENSE). */
#include "nb_mac.h"
#include "nb_ajustes.h"
#include "mac_nb.h"
#include "RRC/LITE/proto_NB_IoT.h"
#include "UTIL/LOG/log.h"
#include "assertions.h"

extern int nbiot_ra_npdcch_rmax, nbiot_nprach_period_ms, nbiot_nprach_start_ms, nbiot_nprach_sc_offset, nbiot_nprach_num_sc;   /* PHY */
int nb_tono_fuera_nprach(void);

typedef struct eutra_bandentry_NB_s {
  //this should be the colum order of the table below (eutra_bandtable)
  int16_t   band;
  uint32_t  ul_min;
  uint32_t  ul_max;
  uint32_t  dl_min;
  uint32_t  dl_max;
  uint32_t  N_OFFs_DL;
} eutra_bandentry_NB_IoT_t;

//[BAND] [FUL_low] [FUL_hi] [FDL_low] [FDL_hig] [NOFF_DL]
static const eutra_bandentry_NB_IoT_t eutra_bandtable[] = {
  { 1, 19200, 19800, 21100, 21700, 0},
  { 2, 18500, 19100, 19300, 19900, 6000},
  { 3, 17100, 17850, 18050, 18800, 12000},
  { 5,  8240,  8490,  8690,  8940, 24000},
  { 8,  8800, 9150,  9250,  9600, 34500},
  {11, 14279, 14529, 14759, 15009, 47500},
  {12,  6980,  7160,  7280,  7460, 50100},
  {13,  7770,  7870,  7460,  7560, 51800},
  {17,  7040,  7160,  7340,  7460, 57300},
  {18,  8150,  9650,  8600, 10100, 58500},
  {19,  8300,  8450,  8750,  8900, 60000},
  {20,  8320,  8620,  7910,  8210, 61500},
  {25, 18500, 19150, 19300, 19950, 80400},
  {26, 8140,  8490,  8590,  8940, 86900},
  {28, 7030,  7580,  7580,  8130, 92100},
  {31, 45250, 34900, 46250, 35900, 98700},
  {66, 17100, 18000, 21100, 22000, 664360},
  {70, 16950 , 17100,  19950,  20200, 683360}}; //may not used for Rel.13 equipment

//used for getting the DL Carrier Frequency from the EARFCN
uint32_t from_earfcn_NB_IoT(int eutra_bandP,uint32_t dl_earfcn, float m_dl) {
  int i;
  // float m_dl = 0; //for the moment we fix but maybe should be dynamic (anyway the 0 works for any case)

  AssertFatal(eutra_bandP <= 70,"eutra_band %d > 70\n",eutra_bandP);
    for (i=0;i<= 70 && eutra_bandtable[i].band!=eutra_bandP;i++);
  // this function is given by TS 36.104 Release 13.2 CH 5.7.3
  return(eutra_bandtable[i].dl_min + 0.0025*(2*m_dl+1)+(dl_earfcn-(eutra_bandtable[i].N_OFFs_DL/10)))*100000;
}


int32_t get_uldl_offset_NB_IoT(int eutra_band) {
  return(-eutra_bandtable[eutra_band].dl_min + eutra_bandtable[eutra_band].ul_min);
}


static nfapi_config_request_t fapi;

static void fisica_mib(const rrc_eNB_carrier_data_NB_IoT_t *p)
{
  const long *region = p->sib1_NB_IoT->eutraControlRegionSize_r13;
  nfapi_config_NB_IoT_t *nb = &fapi.nb_iot_config;

  fapi.sch_config.physical_cell_id.value = p->physCellId;
  fapi.nfapi_config.rf_bands.rf_band[0] = p->sib1_NB_IoT->freqBandIndicator_r13;
  fapi.subframe_config.dl_cyclic_prefix_type.value = p->Ncp;
  fapi.subframe_config.ul_cyclic_prefix_type.value = p->Ncp_UL;
  fapi.rf_config.tx_antenna_ports.value = p->p_eNB;
  fapi.nfapi_config.earfcn.value = 9370;   /* no se usa: la frecuencia sale del .conf */
  nb->assumed_crs_aps.value = -1;
  nb->control_region_size.value = -1;
  switch (p->mib_NB_IoT.message.operationModeInfo_r13.present) {
  case MasterInformationBlock_NB__operationModeInfo_r13_PR_inband_SamePCI_r13:
    nb->operating_mode.value = 0;
    nb->prb_index.value = 22;              /* el PRB del ancla, igual que RB_IoT_ID de la capa física */
    if (region) nb->control_region_size.value = *region;
    break;
  case MasterInformationBlock_NB__operationModeInfo_r13_PR_inband_DifferentPCI_r13:
    nb->operating_mode.value = 1;
    nb->assumed_crs_aps.value = p->mib_NB_IoT.message.operationModeInfo_r13.choice.inband_DifferentPCI_r13.eutra_NumCRS_Ports_r13;
    if (region) nb->control_region_size.value = *region;
    break;
  case MasterInformationBlock_NB__operationModeInfo_r13_PR_guardband_r13:
    nb->operating_mode.value = 2;
    break;
  default:
    nb->operating_mode.value = 3;
    nb->prb_index.value = -1;
    break;
  }
  if (nb->operating_mode.value < 2 && !region) LOG_E(MAC, "in-band sin eutraControlRegionSize\n");
}

static void fisica_sib2(const RadioResourceConfigCommonSIB_NB_r13_t *r, int pci)
{
  nfapi_config_NB_IoT_t *nb = &fapi.nb_iot_config;
  const NPRACH_ConfigSIB_NB_r13_t *n = &r->nprach_Config_r13;
  const NPUSCH_ConfigCommon_NB_r13_t *u = &r->npusch_ConfigCommon_r13;

#define NIVEL(i) do {                                                                                                  \
    const NPRACH_Parameters_NB_r13_t *x = n->nprach_ParametersList_r13.list.count > i ?                                \
                                          n->nprach_ParametersList_r13.list.array[i] : NULL;                           \
    nb->nprach_config_##i##_enabled.value = x != NULL;                                                                 \
    if (!x) break;                                                                                                     \
    nb->nprach_config_##i##_cp_length.value = n->nprach_CP_Length_r13;                                                 \
    nb->nprach_config_##i##_sf_periodicity.value = x->nprach_Periodicity_r13;                                          \
    nb->nprach_config_##i##_start_time.value = x->nprach_StartTime_r13;                                                \
    nb->nprach_config_##i##_subcarrier_offset.value = x->nprach_SubcarrierOffset_r13;                                  \
    nb->nprach_config_##i##_number_of_subcarriers.value = x->nprach_NumSubcarriers_r13;                                \
    nb->nprach_config_##i##_number_of_repetitions_per_attempt.value = x->numRepetitionsPerPreambleAttempt_r13;         \
  } while (0)
  NIVEL(0);
  NIVEL(1);
  NIVEL(2);
#undef NIVEL

  fapi.rf_config.reference_signal_power.value = r->npdsch_ConfigCommon_r13.nrs_Power_r13;
  if (u->dmrs_Config_r13) {                /* TS 36.331, NPUSCH-Config-NB: sin secuencia, sale del PCI */
    nb->three_tone_base_sequence.value = u->dmrs_Config_r13->threeTone_BaseSequence_r13 ? *u->dmrs_Config_r13->threeTone_BaseSequence_r13 : pci % 12;
    nb->six_tone_base_sequence.value = u->dmrs_Config_r13->sixTone_BaseSequence_r13 ? *u->dmrs_Config_r13->sixTone_BaseSequence_r13 : pci % 14;
    nb->twelve_tone_base_sequence.value = u->dmrs_Config_r13->twelveTone_BaseSequence_r13 ? *u->dmrs_Config_r13->twelveTone_BaseSequence_r13 : pci % 30;
    nb->three_tone_cyclic_shift.value = u->dmrs_Config_r13->threeTone_CyclicShift_r13;
    nb->six_tone_cyclic_shift.value = u->dmrs_Config_r13->sixTone_CyclicShift_r13;
  }
  fapi.uplink_reference_signal_config.uplink_rs_hopping.value = u->ul_ReferenceSignalsNPUSCH_r13.groupHoppingEnabled_r13 != 0;
  fapi.uplink_reference_signal_config.group_assignment.value = u->ul_ReferenceSignalsNPUSCH_r13.groupAssignmentNPUSCH_r13;
  nb->dl_gap_config_enable.value = r->dl_Gap_r13 != NULL;
  if (r->dl_Gap_r13) {
    nb->dl_gap_threshold.value = r->dl_Gap_r13->dl_GapThreshold_r13;
    nb->dl_gap_duration_coefficient.value = r->dl_Gap_r13->dl_GapDurationCoeff_r13;
    nb->dl_gap_periodicity.value = r->dl_Gap_r13->dl_GapPeriodicity_r13;
  }
}

static int min_int(int a, int b) { return a < b ? a : b; }

/* El RRC ya tiene la información de sistema: arrancan la capa física y el planificador */
void mac_nb_configurar(int cc, const rrc_eNB_carrier_data_NB_IoT_t *p)
{
  static const int periodo[8] = {40, 80, 160, 240, 320, 640, 1280, 2560}, desplaza[7] = {0, 12, 24, 36, 2, 18, 34};
  static const int ventana[8] = {2, 3, 4, 5, 6, 7, 8, 10}, contencion[8] = {1, 2, 3, 4, 8, 16, 32, 64};   /* periodos del NPDCCH */
  static const double g[8] = {1.5, 2, 4, 8, 16, 32, 48, 64};
  const RadioResourceConfigCommonSIB_NB_r13_t *r = &p->sib2_NB_IoT->radioResourceConfigCommon_r13;
  const int niveles = r->nprach_Config_r13.nprach_ParametersList_r13.list.count, sib1 = p->mib_NB_IoT.message.schedulingInfoSIB1_r13;
  const int en_nprach = nb_ajustes()->ul_en_nprach;

  AssertFatal(niveles > 0, "el SIB2 no trae configuracion del NPRACH\n");
  AssertFatal(sib1 >= 0 && sib1 <= 11, "schedulingInfoSIB1 %d no existe\n", sib1);
  fisica_mib(p);
  fisica_sib2(r, p->physCellId);

  const NPRACH_Parameters_NB_r13_t *n = r->nprach_Config_r13.nprach_ParametersList_r13.list.array[0];
  nbiot_ra_npdcch_rmax = 1 << n->npdcch_NumRepetitions_RA_r13;
  nbiot_nprach_period_ms = periodo[n->nprach_Periodicity_r13];
  nbiot_nprach_start_ms = 8 << n->nprach_StartTime_r13;
  nbiot_nprach_sc_offset = desplaza[n->nprach_SubcarrierOffset_r13];
  nbiot_nprach_num_sc = 12 * (n->nprach_NumSubcarriers_r13 + 1);

  PHY_Config_NB_IoT_t fisica = {.mod_id = 0, .CC_id = cc, .get_MIB = 1, .get_COMMON = 1, .cfg = &fapi};
  PHY_config_req_NB_IoT(&fisica);

  const RACH_Info_NB_r13_t *rach = r->rach_ConfigCommon_r13.rach_InfoList_r13.list.array[0];
  const int periodo_css = (1 << n->npdcch_NumRepetitions_RA_r13) * g[n->npdcch_StartSF_CSS_RA_r13];
  const int repite = 4 << sib1 % 3;        /* TS 36.213, tablas 16.4.1.3-3 y -4 */
  nb_mac_config_t c = {
    .sib1_periodo = 256 / repite,
    .sib1_inicio = repite == 16 ? p->physCellId % 2 : p->physCellId % (16 / repite) * 16,
    .si_ventana = 160, .si_cada = 4, .si_desfase = 10, .si_repeticion = 40,   /* lo que anuncia el SIB1 (asn1_msg_NB_IoT.c) */
    .si_bits = 680, .si = get_NB_IoT_SIB23(),
    .css_g = (int)g[n->npdcch_StartSF_CSS_RA_r13],
    .rar_ventana = min_int(10240, ventana[rach->ra_ResponseWindowSize_r13] * periodo_css),   /* TS 36.321, 5.1.4 y 5.1.5 */
    .contencion = min_int(10240, contencion[rach->mac_ContentionResolutionTimer_r13] * periodo_css),
    .uss_rmax = 4, .uss_g = nb_ajustes()->uss_g8 ? 8 : 2,
    .ack_rep = 1 << n->numRepetitionsPerPreambleAttempt_r13,
    .nprach_periodo = nbiot_nprach_period_ms,
    .nprach_ocupa = nbiot_nprach_start_ms + 12,                               /* dos repeticiones de 5,6 ms */
    .msg3_mcs = nb_ajustes()->msg3_mcs,
    .un_receptor = en_nprach, .tono_apartado = en_nprach ? nb_tono_fuera_nprach() : -1,
    .ul_adaptativa = nb_ajustes()->ul_adaptativa,
  };
  for (int i = 0; i < 3; i++)
    c.css_rmax[i] = 1 << r->nprach_Config_r13.nprach_ParametersList_r13.list.array[i < niveles ? i : 0]->npdcch_NumRepetitions_RA_r13;
  mac_nb_iniciar(&c);
}
