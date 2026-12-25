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
#include <string.h>
#include "si_nb.h"
#include "openair2/MAC_NB/mac_nb.h"
#include "MESSAGES/asn1_msg_NB_IoT.h"
#include "UTIL/LOG/log.h"
#include "assertions.h"

static nb_si_t si;

const uint8_t *nb_si_mib(uint32_t trama, uint32_t hipertrama, uint8_t *n)
{
  if (trama % 64 == 0) si.n_mib = do_MIB_NB_IoT(&si, si.conf.N_RB_DL[0], trama, hipertrama);
  AssertFatal(si.n_mib && si.n_mib <= NBIOT_BCCH_BYTES, "Invalid MIB-NB size %u\n", si.n_mib);
  *n = si.n_mib;
  return si.pdu_mib;
}

const uint8_t *nb_si_sib1(uint32_t hipertrama, uint8_t *n)
{
  const uint8_t alta = (uint8_t)(hipertrama >> 2);   /* es lo único del SIB1 que cambia con el tiempo */
  if (alta != si.hipertrama_sib1) {
    memset(si.pdu_sib1, 0, sizeof si.pdu_sib1);
    si.n_sib1 = do_SIB1_NB_IoT(&si, &si.conf, hipertrama);
    si.hipertrama_sib1 = alta;
  }
  AssertFatal(si.n_sib1 && si.n_sib1 <= NBIOT_BCCH_BYTES, "Invalid SIB1-NB size %u\n", si.n_sib1);
  *n = si.n_sib1;
  return si.pdu_sib1;
}

void nb_si_iniciar(const RrcConfigurationReq *configuracion)
{
  uint8_t n;
  si.conf = *configuracion;
  nb_si_mib(0, 0, &n);
  si.hipertrama_sib1 = 0xFF;                         /* que lo codifique */
  nb_si_sib1(0, &n);
  LOG_I(RRC, "Dump SIB1 NB-IoT content\n");
  for (int i = 0; i < 32; i++) printf("%02X ", si.pdu_sib1[i]);
  printf("\n");
  do_SIB23_NB_IoT(&si, &si.conf);
  mac_nb_configurar(&si);
}
