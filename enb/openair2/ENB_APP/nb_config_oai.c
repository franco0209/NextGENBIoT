/* nextGeNBIot (2026): la configuración del eNB (nb/config) puesta en los mensajes de OAI. */
#include <arpa/inet.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "nb_config_oai.h"

#include "ACK-NACK-NumRepetitions-NB-r13.h"
#include "BCCH-Config-NB-r13.h"
#include "NPRACH-ConfigSIB-NB-r13.h"
#include "NPRACH-Parameters-NB-r13.h"
#include "PCCH-Config-NB-r13.h"
#include "PCCH-Config.h"
#include "PowerRampingParameters.h"
#include "PreambleTransMax.h"
#include "RACH-Info-NB-r13.h"
#include "UE-TimersAndConstants-NB-r13.h"
#include "UplinkPowerControlCommon-NB-r13.h"

/* nb_config.cpp da posiciones de sus listas y aquí se usan como valores del ASN.1: el último de cada lista lo prueba */
_Static_assert(RACH_Info_NB_r13__ra_ResponseWindowSize_r13_pp10 == 7, "raResponseWindowSize");
_Static_assert(RACH_Info_NB_r13__mac_ContentionResolutionTimer_r13_pp64 == 7, "macContentionResolutionTimer");
_Static_assert(PowerRampingParameters__powerRampingStep_dB6 == 3, "powerRampingStep");
_Static_assert(PowerRampingParameters__preambleInitialReceivedTargetPower_dBm_90 == 15, "preambleInitialReceivedTargetPower");
_Static_assert(PreambleTransMax_n200 == 10, "preambleTransMax");
_Static_assert(BCCH_Config_NB_r13__modificationPeriodCoeff_r13_n128 == 3, "modificationPeriodCoeff");
_Static_assert(PCCH_Config_NB_r13__defaultPagingCycle_r13_rf1024 == 3, "defaultPagingCycle");
_Static_assert(PCCH_Config_NB_r13__npdcch_NumRepetitionPaging_r13_r8 == 3, "npdcch_NumRepetitionPaging");
_Static_assert(PCCH_Config__defaultPagingCycle_rf256 == 3, "ciclo de paging del S1 Setup");
_Static_assert(NPRACH_ConfigSIB_NB_r13__nprach_CP_Length_r13_us266dot7 == 1, "nprach_CP_Length");
_Static_assert(NPRACH_Parameters_NB_r13__nprach_Periodicity_r13_ms2560 == 7, "nprach_Periodicity");
_Static_assert(NPRACH_Parameters_NB_r13__nprach_StartTime_r13_ms1024 == 7, "nprach_StartTime");
_Static_assert(NPRACH_Parameters_NB_r13__nprach_SubcarrierOffset_r13_n2 == 4 &&
               NPRACH_Parameters_NB_r13__nprach_SubcarrierOffset_r13_n34 == 6, "nprach_SubcarrierOffset");
_Static_assert(NPRACH_Parameters_NB_r13__nprach_NumSubcarriers_r13_n48 == 3, "nprach_NumSubcarriers");
_Static_assert(NPRACH_Parameters_NB_r13__nprach_SubcarrierMSG3_RangeStart_r13_one == 3, "nprach_SubcarrierMSG3_RangeStart");
_Static_assert(NPRACH_Parameters_NB_r13__maxNumPreambleAttemptCE_r13_n10 == 6, "maxNumPreambleAttemptCE");
_Static_assert(NPRACH_Parameters_NB_r13__npdcch_NumRepetitions_RA_r13_r2048 == 11, "npdcch_NumRepetitions_RA");
_Static_assert(NPRACH_Parameters_NB_r13__npdcch_StartSF_CSS_RA_r13_v64 == 7, "npdcch_StartSF_CSS_RA");
_Static_assert(NPRACH_Parameters_NB_r13__npdcch_Offset_RA_r13_threeEighth == 3, "npdcch_Offset_RA");
_Static_assert(ACK_NACK_NumRepetitions_NB_r13_r128 == 7, "ack_NACK_NumRepetitions");
_Static_assert(UplinkPowerControlCommon_NB_r13__alpha_r13_al1 == 7, "npusch_alpha");
_Static_assert(UE_TimersAndConstants_NB_r13__t300_r13_ms60000 == 7 && UE_TimersAndConstants_NB_r13__t301_r13_ms60000 == 7, "t300, t301");
_Static_assert(UE_TimersAndConstants_NB_r13__t310_r13_ms8000 == 6 && UE_TimersAndConstants_NB_r13__t311_r13_ms30000 == 6, "t310, t311");
_Static_assert(UE_TimersAndConstants_NB_r13__n310_r13_n20 == 7 && UE_TimersAndConstants_NB_r13__n311_r13_n10 == 7, "n310, n311");

void nb_config_arrancar(const char *archivo)
{
  char error[600];
  if (nb_config_leer(archivo, &nb_config_vigente, &nb_ajustes_vigentes, error, sizeof(error))) {
    fprintf(stderr, "[CONFIG] %s\n", error);
    exit(EXIT_FAILURE);
  }
  if (nb_config_vigente.claves_sin_efecto)
    printf("[CONFIG] %d claves del .conf no hacen nada en este eNB (de LTE o de funciones quitadas)\n",
           nb_config_vigente.claves_sin_efecto);
  nb_ajustes_registrar();
}

void nb_config_para_rrc(RrcConfigurationReq *r)
{
  const nb_config_t *c = nb_config();
  memset(r, 0, sizeof(*r));
  r->cell_identity = c->eNB_ID;
  r->tac = c->tac;
  r->mcc = c->mcc;
  r->mnc = c->mnc;
  r->mnc_digit_length = c->mnc_cifras;

  for (int cc = 0; cc < MAX_NUM_CCs; cc++) {
    r->frame_type[cc] = FDD;
    r->prefix_type[cc] = r->prefix_type_UL[cc] = NORMAL;
    r->eutra_band[cc] = c->eutra_band;
    r->downlink_frequency[cc] = c->downlink_frequency;
    r->uplink_frequency_offset[cc] = c->uplink_frequency_offset;
    r->Nid_cell[cc] = c->Nid_cell;
    r->N_RB_DL[cc] = c->N_RB_DL;

    r->rach_raResponseWindowSize_NB[cc] = c->sib.rach_raResponseWindowSize;
    r->rach_macContentionResolutionTimer_NB[cc] = c->sib.rach_macContentionResolutionTimer;
    r->rach_powerRampingStep_NB[cc] = c->sib.rach_powerRampingStep;
    r->rach_preambleInitialReceivedTargetPower_NB[cc] = c->sib.rach_preambleInitialReceivedTargetPower;
    r->rach_preambleTransMax_CE_NB[cc] = c->sib.rach_preambleTransMax_CE;
    r->bcch_modificationPeriodCoeff_NB[cc] = c->sib.bcch_modificationPeriodCoeff;
    r->pcch_defaultPagingCycle_NB[cc] = c->sib.pcch_defaultPagingCycle;
    r->nprach_CP_Length[cc] = c->sib.nprach_CP_Length;
    r->nprach_Periodicity[cc] = c->sib.nprach_Periodicity;
    r->nprach_StartTime[cc] = c->sib.nprach_StartTime;
    r->nprach_SubcarrierOffset[cc] = c->sib.nprach_SubcarrierOffset;
    r->nprach_NumSubcarriers[cc] = c->sib.nprach_NumSubcarriers;
    r->nprach_SubcarrierMSG3_RangeStart[cc] = c->sib.nprach_SubcarrierMSG3_RangeStart;
    r->maxNumPreambleAttemptCE_NB[cc] = c->sib.maxNumPreambleAttemptCE;
    r->npdcch_NumRepetitions_RA[cc] = c->sib.npdcch_NumRepetitions_RA;
    r->npdcch_StartSF_CSS_RA[cc] = c->sib.npdcch_StartSF_CSS_RA;
    r->npdcch_Offset_RA[cc] = c->sib.npdcch_Offset_RA;
    /* O10 (docs/correcciones.md): el detector NPRACH solo usa la primera repetición, así que se anuncia una */
    r->numRepetitionsPerPreambleAttempt_NB[cc] = NPRACH_Parameters_NB_r13__numRepetitionsPerPreambleAttempt_r13_n1;
    const int avisos = nb_ajustes()->paging;
    r->pcch_npdcch_NumRepetitionPaging_NB[cc] = avisos == 8 ? 3 : avisos / 2;   /* r1, r2, r4, r8 */
    r->npdsch_nrs_Power[cc] = c->sib.npdsch_nrs_Power;
    r->npusch_ack_nack_numRepetitions_NB[cc] = c->sib.npusch_ack_nack_numRepetitions;
    r->npusch_threeTone_CyclicShift_r13[cc] = c->sib.npusch_threeTone_CyclicShift;
    r->npusch_sixTone_CyclicShift_r13[cc] = c->sib.npusch_sixTone_CyclicShift;
    r->npusch_groupHoppingEnabled[cc] = c->sib.npusch_groupHoppingEnabled;
    r->npusch_groupAssignmentNPUSCH_r13[cc] = c->sib.npusch_groupAssignment;
    r->npusch_p0_NominalNPUSCH[cc] = c->sib.npusch_p0_Nominal;
    r->npusch_alpha[cc] = c->sib.npusch_alpha;
    r->deltaPreambleMsg3[cc] = c->sib.deltaPreambleMsg3;
    r->ue_TimersAndConstants_t300_NB[cc] = c->sib.t300;
    r->ue_TimersAndConstants_t301_NB[cc] = c->sib.t301;
    r->ue_TimersAndConstants_t310_NB[cc] = c->sib.t310;
    r->ue_TimersAndConstants_t311_NB[cc] = c->sib.t311;
    r->ue_TimersAndConstants_n310_NB[cc] = c->sib.n310;
    r->ue_TimersAndConstants_n311_NB[cc] = c->sib.n311;
  }
}

void nb_config_para_s1ap(s1ap_register_enb_req_t *r)
{
  const nb_config_t *c = nb_config();
  memset(r, 0, sizeof(*r));
  r->eNB_id = c->eNB_ID;
  r->cell_type = c->celda_domestica ? CELL_HOME_ENB : CELL_MACRO_ENB;
  r->eNB_name = nb_config_vigente.eNB_name;
  r->tac = c->tac;
  r->mcc = c->mcc;
  r->mnc = c->mnc;
  r->mnc_digit_length = c->mnc_cifras;
  r->default_drx = (paging_drx_t)c->drx_s1;

  r->nb_mme = c->mmes; /* S1AP usa solo el primero, y avisa si hay más */
  r->mme_ip_address[0].ipv4 = c->mme_usa_ipv4;
  r->mme_ip_address[0].ipv6 = c->mme_usa_ipv6;
  _Static_assert(sizeof(r->mme_ip_address[0].ipv4_address) == sizeof(c->mme_ipv4), "dirección IPv4 del MME");
  _Static_assert(sizeof(r->mme_ip_address[0].ipv6_address) == sizeof(c->mme_ipv6), "dirección IPv6 del MME");
  memcpy(r->mme_ip_address[0].ipv4_address, c->mme_ipv4, sizeof(c->mme_ipv4));
  memcpy(r->mme_ip_address[0].ipv6_address, c->mme_ipv6, sizeof(c->mme_ipv6));
  r->sctp_in_streams = c->sctp_entrada;
  r->sctp_out_streams = c->sctp_salida;

  r->enb_ip_address.ipv4 = 1;
  inet_ntop(AF_INET, &c->ip_s1_mme, r->enb_ip_address.ipv4_address, sizeof(r->enb_ip_address.ipv4_address));
}
