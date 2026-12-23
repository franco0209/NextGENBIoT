/* Modificado para nextGeNBIot (2026-12): O10 (docs/correcciones.md). */
/* Modified for Narrowcast-NB (2026): this file differs from OAI develop-nb-iot 677bbab. See git log. */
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
                                enb_app.c
                             -------------------
  AUTHOR  : Laurent Winckel, Sebastien ROUX, Lionel GAUTHIER, Navid Nikaein
  COMPANY : EURECOM
  EMAIL   : Lionel.Gauthier@eurecom.fr and Navid Nikaein
*/

#include <stdlib.h>

#include "enb_app.h"
#include "nb_config_oai.h"
#include "assertions.h"
#include "log.h"

/*------------------------------------------------------------------------------*/
static void configurar_rrc(void)
{
  MessageDef *msg_p = itti_alloc_new_message(TASK_ENB_APP, RRC_CONFIGURATION_REQ);

  nb_config_para_rrc(&RRC_CONFIGURATION_REQ(msg_p));
  itti_send_msg_to_task(TASK_RRC_ENB, ENB_MODULE_ID_TO_INSTANCE(0), msg_p);
}

/*------------------------------------------------------------------------------*/
static void registrar_en_el_mme(void)
{
  MessageDef *msg_p = itti_alloc_new_message(TASK_ENB_APP, S1AP_REGISTER_ENB_REQ);

  nb_config_para_s1ap(&S1AP_REGISTER_ENB_REQ(msg_p));
  LOG_I(ENB_APP, "[eNB 0] eNB_app_register for instance %d\n", ENB_MODULE_ID_TO_INSTANCE(0));
  itti_send_msg_to_task(TASK_S1AP, ENB_MODULE_ID_TO_INSTANCE(0), msg_p);
}

/*------------------------------------------------------------------------------*/
void *eNB_app_task(void *args_p)
{
  MessageDef                     *msg_p           = NULL;
  const char                     *msg_name        = NULL;
  instance_t                      instance;
  int                             result;

  /* for no gcc warnings */
  (void)instance;

  itti_mark_task_ready (TASK_ENB_APP);

  configurar_rrc();
  registrar_en_el_mme();

  do {
    // Wait for a message
    itti_receive_msg (TASK_ENB_APP, &msg_p);

    msg_name = ITTI_MSG_NAME (msg_p);
    instance = ITTI_MSG_INSTANCE (msg_p);

    switch (ITTI_MSG_ID(msg_p)) {
    case TERMINATE_MESSAGE:
      itti_exit_task ();
      break;

    case MESSAGE_TEST:
      LOG_I(ENB_APP, "Received %s\n", ITTI_MSG_NAME(msg_p));
      break;

    case S1AP_REGISTER_ENB_CNF: {
      /* Primer enlace con el MME: se enciende la celda. De mantenerlo se ocupa S1AP */
      LOG_I(ENB_APP, "[eNB %d] %s\n", instance, msg_name);
      MessageDef *msg_init_p = itti_alloc_new_message (TASK_ENB_APP, INITIALIZE_MESSAGE);
      itti_send_msg_to_task (TASK_L2L1, INSTANCE_DEFAULT, msg_init_p);
      break;
    }

    default:
      LOG_E(ENB_APP, "Received unexpected message %s\n", msg_name);
      break;
    }

    result = itti_free (ITTI_MSG_ORIGIN_ID(msg_p), msg_p);
    AssertFatal (result == EXIT_SUCCESS, "Failed to free memory (%d)!\n", result);
  } while (1);

  return NULL;
}
