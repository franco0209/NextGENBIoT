/* Modificado para nextGeNBIot (2026-12): E7, fuera las tareas NAS y RRC del telefono. */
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

#include "intertask_interface.h"
#include "create_tasks.h"
#include "s1ap_nb.h"
#include "RRC/NB/rrc_nb.h"
#include "enb_app.h"

int create_tasks(void)
{
  static const struct { task_id_t cual; void *(*que)(void *); } tareas[] = {
    {TASK_L2L1, l2l1_task}, {TASK_ENB_APP, eNB_app_task}, {TASK_S1AP, s1ap_eNB_task}, {TASK_RRC_ENB, rrc_enb_task},
  };
  int mal = 0;
  itti_wait_ready(1);                    /* ninguna empieza hasta que estén todas */
  for (size_t i = 0; i < sizeof tareas / sizeof *tareas; i++) mal |= itti_create_task(tareas[i].cual, tareas[i].que, NULL) < 0;
  if (!mal) itti_wait_ready(0);
  return mal ? -1 : 0;
}
