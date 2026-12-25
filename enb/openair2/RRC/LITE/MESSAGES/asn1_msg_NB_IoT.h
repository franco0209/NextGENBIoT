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

/* nextGeNBIot: los mensajes de bajada que codifica el código del fork; los demás, en RRC/NB/codec_nb.c. Devuelven los bytes */
#ifndef ASN1_MSG_NB_IOT_H
#define ASN1_MSG_NB_IOT_H
#include "RRC/NB/si_nb.h"

uint8_t do_MIB_NB_IoT(nb_si_t *si, uint16_t N_RB_DL, uint32_t frame, uint32_t hyper_frame);
uint8_t do_SIB1_NB_IoT(nb_si_t *si, RrcConfigurationReq *configuration, uint32_t hyper_frame);
uint8_t do_SIB23_NB_IoT(nb_si_t *si, RrcConfigurationReq *configuration);
uint8_t do_RRCConnectionSetup_NB_IoT(uint8_t *buffer, uint8_t transaccion);   /* Msg4; buffer, de 255 bytes o más */
#endif
