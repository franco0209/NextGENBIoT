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

/* file: lte_sync_time.c
   purpose: coarse timing synchronization for LTE (using PSS)
   author: florian.kaltenberger@eurecom.fr, oscar.tonelli@yahoo.it
   date: 22.10.2009
*/

//#include <string.h>
#include "defs_NB_IoT.h"
#include "PHY/defs_NB_IoT.h"
#include "PHY/extern_NB_IoT.h"
// #include "SCHED/extern_NB_IoT.h"
#include <math.h>

#ifdef OPENAIR2
#include "LAYER2/MAC/defs.h"
#include "LAYER2/MAC/extern.h"
#include "RRC/LITE/extern.h"
#include "PHY_INTERFACE/extern.h"
#endif
//#define DEBUG_PHY

int* sync_corr_ue0 = NULL;
// int* sync_corr_ue1 = NULL;
// int* sync_corr_ue2 = NULL;
int sync_tmp[2048*4] __attribute__((aligned(32)));
short syncF_tmp[2048*2] __attribute__((aligned(32)));

static inline int abs32(int x)
{
  return (((int)((short*)&x)[0])*((int)((short*)&x)[0]) + ((int)((short*)&x)[1])*((int)((short*)&x)[1]));
}

#ifdef DEBUG_PHY
int debug_cnt=0;
#endif

#define SHIFT 17


//#define DEBUG_PHY

// int lte_sync_time_eNB(int32_t **rxdata, ///rx data in time domain
//                       LTE_DL_FRAME_PARMS *frame_parms,
//                       uint32_t length,
//                       uint32_t *peak_val_out,
//                       uint32_t *sync_corr_eNB)
// {

//   // perform a time domain correlation using the oversampled sync sequence

//   unsigned int n, ar, peak_val, peak_pos;
//   uint64_t mean_val;
//   int result;
//   short *primary_synch_time;
//   int eNB_id = frame_parms->Nid_cell%3;

//   // msg("[SYNC TIME] Calling sync_time_eNB(%p,%p,%d,%d)\n",rxdata,frame_parms,eNB_id,length);
//   if (sync_corr_eNB == NULL) {
//     LOG_E(PHY,"[SYNC TIME] sync_corr_eNB not yet allocated! Exiting.\n");
//     return(-1);
//   }

//   switch (eNB_id) {
//   case 0:
//     primary_synch_time = (short*)primary_synch0_time;
//     break;

//   case 1:
//     primary_synch_time = (short*)primary_synch1_time;
//     break;

//   case 2:
//     primary_synch_time = (short*)primary_synch2_time;
//     break;

//   default:
//     LOG_E(PHY,"[SYNC TIME] Illegal eNB_id!\n");
//     return (-1);
//   }

//   peak_val = 0;
//   peak_pos = 0;
//   mean_val = 0;

//   for (n=0; n<length; n+=4) {

//     sync_corr_eNB[n] = 0;

//     if (n<(length-frame_parms->ofdm_symbol_size-frame_parms->nb_prefix_samples)) {

//       //calculate dot product of primary_synch0_time and rxdata[ar][n] (ar=0..nb_ant_rx) and store the sum in temp[n];
//       for (ar=0; ar<frame_parms->nb_antennas_rx; ar++)  {

//         result = dot_product((short*)primary_synch_time, (short*) &(rxdata[ar][n]), frame_parms->ofdm_symbol_size, SHIFT);
//         //((short*)sync_corr)[2*n]   += ((short*) &result)[0];
//         //((short*)sync_corr)[2*n+1] += ((short*) &result)[1];
//         sync_corr_eNB[n] += abs32(result);

//       }

//     }

//     /*
//     if (eNB_id == 2) {
//       printf("sync_time_eNB %d : %d,%d (%d)\n",n,sync_corr_eNB[n],mean_val,
//        peak_val);
//     }
//     */
//     mean_val += sync_corr_eNB[n];

//     if (sync_corr_eNB[n]>peak_val) {
//       peak_val = sync_corr_eNB[n];
//       peak_pos = n;
//     }
//   }

//   mean_val/=length;

//   *peak_val_out = peak_val;

//   if (peak_val <= (40*(uint32_t)mean_val)) {
//     LOG_D(PHY,"[SYNC TIME] No peak found (%u,%u,%"PRIu64",%"PRIu64")\n",peak_pos,peak_val,mean_val,40*mean_val);
//     return(-1);
//   } else {
//     LOG_D(PHY,"[SYNC TIME] Peak found at pos %u, val = %u, mean_val = %"PRIu64"\n",peak_pos,peak_val,mean_val);
//     return(peak_pos);
//   }

// }

// #ifdef PHY_ABSTRACTION
// #include "SIMULATION/TOOLS/defs.h"
// #include "SIMULATION/RF/defs.h"
// //extern channel_desc_t *UE2eNB[NUMBER_OF_UE_MAX][NUMBER_OF_eNB_MAX];

// int lte_sync_time_eNB_emul(PHY_VARS_eNB *phy_vars_eNB,
//                            uint8_t sect_id,
//                            int32_t *sync_val)
// {

//   uint8_t UE_id;
//   uint8_t CC_id = phy_vars_eNB->CC_id;

//   msg("[PHY] EMUL lte_sync_time_eNB_emul eNB %d, sect_id %d\n",phy_vars_eNB->Mod_id,sect_id);
//   *sync_val = 0;

//   for (UE_id=0; UE_id<NB_UE_INST; UE_id++) {
//     //msg("[PHY] EMUL : eNB %d checking UE %d (PRACH %d) PL %d dB\n",phy_vars_eNB->Mod_id,UE_id,PHY_vars_UE_g[UE_id]->generate_prach,UE2eNB[UE_id][phy_vars_eNB->Mod_id]->path_loss_dB);
//     if ((PHY_vars_UE_g[UE_id][CC_id]->generate_prach == 1) && (phy_vars_eNB->Mod_id == (UE_id % NB_eNB_INST))) {
//       *sync_val = 1;
//       return(0);
//     }
//   }

//   return(-1);
// }
// #endif
