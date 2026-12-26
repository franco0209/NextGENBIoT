/* nextGeNBIot (2026): información de sistema NB-IoT (MIB-NB, SIB1-NB, SIB2/3-NB). Una sola celda. */
#ifndef SI_NB_H
#define SI_NB_H
#include <stdint.h>
#include "PHY/impl_defs_lte.h"
#include "BCCH-BCH-Message-NB.h"
#include "BCCH-DL-SCH-Message-NB.h"

enum { NBIOT_BCCH_BYTES = 32, NBIOT_BCCH_TB_BYTES = 85 };   /* sitio para codificar; TBS máximo (680 bits): el resto, a cero (O8) */

/* Por portadora, y solo hay una. Lo rellena nb_config_oai.c. Las estructuras son las de OAI: las usa su codificador */
typedef struct RrcConfigurationReq_s {
  uint32_t            cell_identity;

  uint16_t            tac;

  uint16_t            mcc;
  uint16_t            mnc;
  uint8_t             mnc_digit_length;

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

typedef struct {
  RrcConfigurationReq conf;
  BCCH_BCH_Message_NB_t mib;
  BCCH_DL_SCH_Message_NB_t mensaje_sib1, mensaje_sib23;
  SystemInformationBlockType2_NB_r13_t *sib2;      /* dentro de mensaje_sib23 */
  uint8_t pdu_mib[NBIOT_BCCH_BYTES], pdu_sib1[NBIOT_BCCH_TB_BYTES], pdu_sib23[NBIOT_BCCH_TB_BYTES];
  uint8_t n_mib, n_sib1, hipertrama_sib1;          /* bytes, y los 8 bits altos de la hipertrama que anuncia el SIB1 */
} nb_si_t;

/* La codifica y con ella configura el MAC. Antes de crear el hilo de radio, que usa las dos cosas desde que arranca (O52) */
void nb_si_iniciar(void);

/* En el hilo de radio: lo que toca emitir en esa trama */
const uint8_t *nb_si_mib(uint32_t trama, uint32_t hipertrama, uint8_t *n);
const uint8_t *nb_si_sib1(uint32_t hipertrama, uint8_t *n);
#endif
