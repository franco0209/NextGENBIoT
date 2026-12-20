/* Modificado para nextGeNBIot (2026-12): la bajada entera (qué se manda en cada subtrama incluido) está en nb/phy/dl
 * (transmisor.hpp); aquí solo quedan los bloques que guardan las órdenes del MAC (IF_Module_L1_primitives_NB_IoT.c). */
/* Licensed to the OpenAirInterface (OAI) Software Alliance under one or more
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

/*! \file PHY/LTE_TRANSPORT/SIB_NB_IoT.c
* \Fucntions for the generation of SIB information for NB_IoT,	 TS 36-212, V13.4.0 2017-02
* \author M. KANJ
* \date 2018
* \version 0.0
* \company bcom
* \email: matthieu.kanj@b-com.com
* \note
* \warning
*/


#include "PHY/LTE_TRANSPORT/defs_NB_IoT.h"
#include "PHY/LTE_TRANSPORT/proto_NB_IoT.h"
#include <stdlib.h>

/* Bloques de la bajada (antes en dlsch_coding_NB_IoT.c) */
NB_IoT_eNB_NDLSCH_t *new_eNB_dlsch_NB_IoT(uint8_t type, LTE_DL_FRAME_PARMS *frame_parms)
{
  (void)type;
  (void)frame_parms;
  NB_IoT_eNB_NDLSCH_t *dlsch = calloc(1, sizeof *dlsch);
  if (!dlsch) return NULL;
  dlsch->harq_process = calloc(1, sizeof *dlsch->harq_process);
  if (!dlsch->harq_process) {
    free(dlsch);
    return NULL;
  }
  return dlsch;
}

void free_eNB_dlsch_NB_IoT(NB_IoT_eNB_NDLSCH_t *dlsch)
{
  if (!dlsch) return;
  free(dlsch->harq_process);
  free(dlsch);
}

NB_IoT_eNB_NPDCCH_t *new_eNB_dlcch_NB_IoT(LTE_DL_FRAME_PARMS *frame_parms)
{
  (void)frame_parms;
  return calloc(1, sizeof(NB_IoT_eNB_NPDCCH_t));
}

void free_eNB_dlcch_NB_IoT(NB_IoT_eNB_NPDCCH_t *dlcch) { free(dlcch); }
