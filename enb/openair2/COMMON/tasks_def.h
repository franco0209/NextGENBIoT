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

// This task is mandatory and must always be placed in first position
TASK_DEF(TASK_TIMER,    TASK_PRIORITY_MAX,          10)

// El hilo de radio, como origen de lo que manda el MAC
TASK_DEF(TASK_L2L1,     TASK_PRIORITY_MAX_LEAST,    200)
SUB_TASK_DEF(TASK_L2L1, TASK_MAC_ENB,               200)

TASK_DEF(TASK_RRC_ENB,  TASK_PRIORITY_MED,          200)
TASK_DEF(TASK_S1AP,     TASK_PRIORITY_MED,          200)
TASK_DEF(TASK_ENB_APP,  TASK_PRIORITY_MED,          200)
