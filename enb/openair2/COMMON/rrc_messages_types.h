/* Modificado para nextGeNBIot (2026). Retirada de codigo de OAI sin uso en el eNB NB-IoT. */
/*
 * Licensed to the OpenAirInterface (OAI) Software Alliance under one or more
 * contributor license agreements.  See the NOTICE file distributed with
 * this work for additional information regarding copyright ownership.
 * The OpenAirInterface Software Alliance licenses this file to You under
 * the OAI Public License, Version 1.0  (the "License"); you may not use this file
 * except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *      http://www.openairinterface.org/?page_id=698
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 *-------------------------------------------------------------------------------
 * For more information about the OpenAirInterface (OAI) Software Alliance:
 *      contact@openairinterface.org
 */

/*
 * rrc_messages_types.h
 *
 *  Created on: Oct 24, 2013
 *      Author: winckel and Navid Nikaein
 */

#ifndef RRC_MESSAGES_TYPES_H_
#define RRC_MESSAGES_TYPES_H_

#include "PHY/impl_defs_lte.h"
#include "s1ap_messages_types.h"
#include "SystemInformationBlockType2.h"

//these parameters are set by the configuration files?

typedef struct RrcConfigurationReq_s {
  uint32_t            cell_identity;

  uint16_t            tac;

  uint16_t            mcc;
  uint16_t            mnc;
  uint8_t             mnc_digit_length;

  /* Por portadora. nextGeNBIot: solo lo que el RRC de NB-IoT usa; lo rellena nb_config_oai.c */
  lte_frame_type_t        frame_type[MAX_NUM_CCs];
  lte_prefix_type_t       prefix_type[MAX_NUM_CCs];
  lte_prefix_type_t       prefix_type_UL[MAX_NUM_CCs];
  int16_t                 eutra_band[MAX_NUM_CCs];
  uint32_t                downlink_frequency[MAX_NUM_CCs];
  int32_t                 uplink_frequency_offset[MAX_NUM_CCs];
  int16_t                 Nid_cell[MAX_NUM_CCs];
  int16_t                 N_RB_DL[MAX_NUM_CCs];

  //NB-IoT------------------------------------------------------------

  //RACH
  long					  rach_raResponseWindowSize_NB[MAX_NUM_CCs];
  long					  rach_macContentionResolutionTimer_NB[MAX_NUM_CCs];
  long					  rach_powerRampingStep_NB[MAX_NUM_CCs];
  long					  rach_preambleInitialReceivedTargetPower_NB[MAX_NUM_CCs];
  long					  rach_preambleTransMax_CE_NB[MAX_NUM_CCs];
  //BCCH
  long					  bcch_modificationPeriodCoeff_NB[MAX_NUM_CCs];
  //PCCH
  long					  pcch_defaultPagingCycle_NB[MAX_NUM_CCs];
  long					  pcch_npdcch_NumRepetitionPaging_NB[MAX_NUM_CCs];
  //NPRACH
  long					  nprach_CP_Length[MAX_NUM_CCs];
  long					  nprach_Periodicity[MAX_NUM_CCs];
  long					  nprach_StartTime[MAX_NUM_CCs];
  long					  nprach_SubcarrierOffset[MAX_NUM_CCs];
  long					  nprach_NumSubcarriers[MAX_NUM_CCs];
  long					  nprach_SubcarrierMSG3_RangeStart[MAX_NUM_CCs];
  long					  maxNumPreambleAttemptCE_NB[MAX_NUM_CCs];
  long					  numRepetitionsPerPreambleAttempt_NB[MAX_NUM_CCs];
  long					  npdcch_NumRepetitions_RA[MAX_NUM_CCs];
  long					  npdcch_StartSF_CSS_RA[MAX_NUM_CCs];
  long					  npdcch_Offset_RA[MAX_NUM_CCs];
  //NPDSCH
  long					  npdsch_nrs_Power[MAX_NUM_CCs];
  //NPUSCH
  long					  npusch_ack_nack_numRepetitions_NB[MAX_NUM_CCs];
  long					  npusch_threeTone_CyclicShift_r13[MAX_NUM_CCs];
  long					  npusch_sixTone_CyclicShift_r13[MAX_NUM_CCs];
  BOOLEAN_t				  npusch_groupHoppingEnabled[MAX_NUM_CCs];
  long					  npusch_groupAssignmentNPUSCH_r13[MAX_NUM_CCs];

  //Uplink power control Common
  long					  npusch_p0_NominalNPUSCH[MAX_NUM_CCs];
  long					  npusch_alpha[MAX_NUM_CCs];
  long					  deltaPreambleMsg3[MAX_NUM_CCs];
  //UE timers and constants
  long					  ue_TimersAndConstants_t300_NB[MAX_NUM_CCs];
  long					  ue_TimersAndConstants_t301_NB[MAX_NUM_CCs];
  long					  ue_TimersAndConstants_t310_NB[MAX_NUM_CCs];
  long					  ue_TimersAndConstants_t311_NB[MAX_NUM_CCs];
  long					  ue_TimersAndConstants_n310_NB[MAX_NUM_CCs];
  long					  ue_TimersAndConstants_n311_NB[MAX_NUM_CCs];
  //---------------------------------------------------------------------------

} RrcConfigurationReq;

#endif /* RRC_MESSAGES_TYPES_H_ */
