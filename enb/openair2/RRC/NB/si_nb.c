/* nextGeNBIot (2026): información de sistema NB-IoT (MIB-NB, SIB1-NB, SIB2/3-NB) y configuración inicial del MAC. Código del
   fork, sacado de RRC/LITE/rrc_eNB.c al retirar el RRC de OAI. */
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
#include "RRC/LITE/defs_NB_IoT.h"
#include "RRC/LITE/proto_NB_IoT.h"
#include "MESSAGES/asn1_msg_NB_IoT.h"
#include "LAYER2/MAC/proto_NB_IoT.h"
#include "UTIL/LOG/log.h"
#include "assertions.h"
#include "rrc_nb.h"

eNB_RRC_INST_NB_IoT *eNB_rrc_inst_NB_IoT;

uint8_t *get_NB_IoT_MIB(int cc, uint32_t frame, uint32_t hyper_frame, uint8_t *size)
{
  rrc_eNB_carrier_data_NB_IoT_t *c = &eNB_rrc_inst_NB_IoT->carrier[cc];
  if (frame % 64 == 0)
    c->sizeof_MIB_NB_IoT = do_MIB_NB_IoT(c, eNB_rrc_inst_NB_IoT->configuration.N_RB_DL[cc],
                                         frame, hyper_frame);
  *size = c->sizeof_MIB_NB_IoT;
  AssertFatal(*size && *size <= NBIOT_BCCH_BYTES, "Invalid MIB-NB size %u\n", *size);
  return c->MIB_NB_IoT;
}

uint8_t *get_NB_IoT_SIB1(uint8_t mod, int cc, uint32_t hyper_frame, uint8_t *size)
{
  rrc_eNB_carrier_data_NB_IoT_t *c = &eNB_rrc_inst_NB_IoT->carrier[cc];
  /* Only the high eight bits of H-SFN vary between SIB1 transmissions. */
  uint8_t msb = (uint8_t)(hyper_frame >> 2);
  if (msb != c->sib1_hyper_msb) {
    memset(c->SIB1_NB_IoT, 0, NBIOT_BCCH_TB_BYTES); /* nextGeNBIot O8: relleno a cero hasta el TBS */
    c->sizeof_SIB1_NB_IoT = do_SIB1_NB_IoT(mod, cc, c, &eNB_rrc_inst_NB_IoT->configuration,
                                            hyper_frame);
    c->sib1_hyper_msb = msb;
  }
  *size = c->sizeof_SIB1_NB_IoT;
  AssertFatal(*size && *size <= NBIOT_BCCH_BYTES, "Invalid SIB1-NB size %u\n", *size);
  return c->SIB1_NB_IoT;
}

uint8_t *get_NB_IoT_SIB23(void)
{
  return eNB_rrc_inst_NB_IoT->carrier[0].SIB23_NB_IoT;
}

static void nb_si_portadora(uint8_t Mod_id, int CC_id, rrc_eNB_carrier_data_NB_IoT_t *carrier, RrcConfigurationReq *configuration, uint32_t frame, uint32_t hyper_frame)
{

 //copy basic parameters
  carrier->physCellId      = configuration->Nid_cell[CC_id];
  carrier->p_rx_eNB   = 1;
  carrier->Ncp             = configuration->prefix_type[CC_id]; //DL Cyclic prefix
  carrier->Ncp_UL           = configuration->prefix_type_UL[CC_id];//UL cyclic prefix
  carrier->dl_CarrierFreq  = configuration->downlink_frequency[CC_id];
  carrier->ul_CarrierFreq  = configuration->downlink_frequency[CC_id]+ configuration->uplink_frequency_offset[CC_id];

  //TODO: verify who allocate memory for sib1_NB_IoT, sib2_NB_IoT, sib3_NB and mib_nb in the carrier before being passed as parameter

  carrier->sizeof_SIB1_NB_IoT  = 0;
  carrier->sizeof_SIB23_NB_IoT = 0;
  carrier->sizeof_MIB_NB_IoT   = 0;

  //MIB
  carrier->MIB_NB_IoT = (uint8_t*) malloc16(NBIOT_BCCH_BYTES); //MIB is 34 bits=5bytes needed
  if (carrier->MIB_NB_IoT) memset(carrier->MIB_NB_IoT, 0, NBIOT_BCCH_BYTES); /* nextGeNBIot O8 */

  AssertFatal(carrier->MIB_NB_IoT != NULL, "MIB-NB allocation failed\n");
  carrier->sizeof_MIB_NB_IoT = do_MIB_NB_IoT(carrier, configuration->N_RB_DL[CC_id], frame, hyper_frame);
  AssertFatal(carrier->sizeof_MIB_NB_IoT <= NBIOT_BCCH_BYTES, "MIB-NB encoding failed\n");

 //SIB1_NB_IoT
  carrier->SIB1_NB_IoT = (uint8_t*) malloc16(NBIOT_BCCH_TB_BYTES); /* nextGeNBIot O8: TBS maximo, a cero */
  if (carrier->SIB1_NB_IoT) memset(carrier->SIB1_NB_IoT, 0, NBIOT_BCCH_TB_BYTES);

  AssertFatal(carrier->SIB1_NB_IoT != NULL, "SIB1-NB allocation failed\n");
  carrier->sizeof_SIB1_NB_IoT = do_SIB1_NB_IoT(Mod_id, CC_id, carrier, configuration, hyper_frame);
  AssertFatal(carrier->sizeof_SIB1_NB_IoT <= NBIOT_BCCH_BYTES, "SIB1-NB encoding failed\n");
  carrier->sib1_hyper_msb = (uint8_t)(hyper_frame >> 2);

  //dump SIB1_NB_IoT

  LOG_I(RRC,"Dump SIB1 NB-IoT content\n");

  for(int i = 0; i<32;i++)
	printf("%02X ",carrier->SIB1_NB_IoT[i]);
  printf("\n");

  //SIB23_NB_IoT
  carrier->SIB23_NB_IoT = (uint8_t*) malloc16(NBIOT_BCCH_TB_BYTES); /* nextGeNBIot O8: TBS maximo, a cero */
  if (carrier->SIB23_NB_IoT) memset(carrier->SIB23_NB_IoT, 0, NBIOT_BCCH_TB_BYTES);

  if (carrier->SIB23_NB_IoT) {
    carrier->sizeof_SIB23_NB_IoT = do_SIB23_NB_IoT(
          Mod_id,
          CC_id,
          carrier,
          configuration
        );

    if (carrier->sizeof_SIB23_NB_IoT == 255) {
      //exit here
    }

    //Configure MAC

rrc_mac_config_req_NB_IoT(Mod_id,
                                  CC_id,
                                  0,
                                  carrier,
                                  (SystemInformationBlockType1_NB_t*) carrier->sib1_NB_IoT,
                                  (RadioResourceConfigCommonSIB_NB_r13_t *) &carrier->sib2_NB_IoT->radioResourceConfigCommon_r13,
                                  (struct PhysicalConfigDedicated_NB_r13 *)NULL,
                                  (struct LogicalChannelConfig_NB_r13 *)NULL,
                                  0,
                                  0
                                  );


  } else {
      LOG_E(RRC, " init_SI: FATAL, no memory for SIB23_NB_IoT allocated\n");
    //exit here
  }
}

void nb_si_iniciar(const RrcConfigurationReq *configuracion)
{
  if (eNB_rrc_inst_NB_IoT == NULL) eNB_rrc_inst_NB_IoT = calloc(1, sizeof(*eNB_rrc_inst_NB_IoT)); /* O10 */
  AssertFatal(eNB_rrc_inst_NB_IoT != NULL, "sin memoria para la informacion de sistema\n");
  eNB_rrc_inst_NB_IoT->configuration = *configuracion;
  for (int cc = 0; cc < MAX_NUM_CCs; cc++)
    nb_si_portadora(0, cc, &eNB_rrc_inst_NB_IoT->carrier[cc], &eNB_rrc_inst_NB_IoT->configuration, 0, 0);
}
