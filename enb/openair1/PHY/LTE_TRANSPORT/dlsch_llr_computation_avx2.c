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

/*! \file PHY/LTE_TRANSPORT/dlsch_llr_computation.c
 * \brief Top-level routines for LLR computation of the PDSCH physical channel from 36-211, V8.6 2009-03
 * \author R. Knopp, F. Kaltenberger,A. Bhamri, S. Aubert, S. Wagner, X Jiang
 * \date 2011
 * \version 0.1
 * \company Eurecom
 * \email: knopp@eurecom.fr,florian.kaltenberger@eurecom.fr,ankit.bhamri@eurecom.fr,sebastien.aubert@eurecom.fr, sebastian.wagner@eurecom.fr
 * \note
 * \warning
 */

#include "PHY/defs.h"
#include "PHY/TOOLS/defs.h"
#include "PHY/extern.h"
#include "defs.h"
#include "extern.h"
#include "PHY/sse_intrin.h"

int16_t ones256[16] __attribute__ ((aligned(32))) = {0xffff,0xffff,0xffff,0xffff,0xffff,0xffff,0xffff,0xffff,0xffff,0xffff,0xffff,0xffff,0xffff,0xffff,0xffff,0xffff};

static __m256i rho_rpi __attribute__ ((aligned(32)));
static __m256i rho_rmi __attribute__ ((aligned(32)));
static __m256i rho_rpi_1_1 __attribute__ ((aligned(32)));
static __m256i rho_rpi_1_3 __attribute__ ((aligned(32)));
static __m256i rho_rpi_1_5 __attribute__ ((aligned(32)));
static __m256i rho_rpi_1_7 __attribute__ ((aligned(32)));
static __m256i rho_rpi_3_1 __attribute__ ((aligned(32)));
static __m256i rho_rpi_3_3 __attribute__ ((aligned(32)));
static __m256i rho_rpi_3_5 __attribute__ ((aligned(32)));
static __m256i rho_rpi_3_7 __attribute__ ((aligned(32)));
static __m256i rho_rpi_5_1 __attribute__ ((aligned(32)));
static __m256i rho_rpi_5_3 __attribute__ ((aligned(32)));
static __m256i rho_rpi_5_5 __attribute__ ((aligned(32)));
static __m256i rho_rpi_5_7 __attribute__ ((aligned(32)));
static __m256i rho_rpi_7_1 __attribute__ ((aligned(32)));
static __m256i rho_rpi_7_3 __attribute__ ((aligned(32)));
static __m256i rho_rpi_7_5 __attribute__ ((aligned(32)));
static __m256i rho_rpi_7_7 __attribute__ ((aligned(32)));
static __m256i rho_rmi_1_1 __attribute__ ((aligned(32)));
static __m256i rho_rmi_1_3 __attribute__ ((aligned(32)));
static __m256i rho_rmi_1_5 __attribute__ ((aligned(32)));
static __m256i rho_rmi_1_7 __attribute__ ((aligned(32)));
static __m256i rho_rmi_3_1 __attribute__ ((aligned(32)));
static __m256i rho_rmi_3_3 __attribute__ ((aligned(32)));
static __m256i rho_rmi_3_5 __attribute__ ((aligned(32)));
static __m256i rho_rmi_3_7 __attribute__ ((aligned(32)));
static __m256i rho_rmi_5_1 __attribute__ ((aligned(32)));
static __m256i rho_rmi_5_3 __attribute__ ((aligned(32)));
static __m256i rho_rmi_5_5 __attribute__ ((aligned(32)));
static __m256i rho_rmi_5_7 __attribute__ ((aligned(32)));
static __m256i rho_rmi_7_1 __attribute__ ((aligned(32)));
static __m256i rho_rmi_7_3 __attribute__ ((aligned(32)));
static __m256i rho_rmi_7_5 __attribute__ ((aligned(32)));
static __m256i rho_rmi_7_7 __attribute__ ((aligned(32)));

static __m256i psi_r_m7_m7 __attribute__ ((aligned(32)));
static __m256i psi_r_m7_m5 __attribute__ ((aligned(32)));
static __m256i psi_r_m7_m3 __attribute__ ((aligned(32)));
static __m256i psi_r_m7_m1 __attribute__ ((aligned(32)));
static __m256i psi_r_m7_p1 __attribute__ ((aligned(32)));
static __m256i psi_r_m7_p3 __attribute__ ((aligned(32)));
static __m256i psi_r_m7_p5 __attribute__ ((aligned(32)));
static __m256i psi_r_m7_p7 __attribute__ ((aligned(32)));
static __m256i psi_r_m5_m7 __attribute__ ((aligned(32)));
static __m256i psi_r_m5_m5 __attribute__ ((aligned(32)));
static __m256i psi_r_m5_m3 __attribute__ ((aligned(32)));
static __m256i psi_r_m5_m1 __attribute__ ((aligned(32)));
static __m256i psi_r_m5_p1 __attribute__ ((aligned(32)));
static __m256i psi_r_m5_p3 __attribute__ ((aligned(32)));
static __m256i psi_r_m5_p5 __attribute__ ((aligned(32)));
static __m256i psi_r_m5_p7 __attribute__ ((aligned(32)));
static __m256i psi_r_m3_m7 __attribute__ ((aligned(32)));
static __m256i psi_r_m3_m5 __attribute__ ((aligned(32)));
static __m256i psi_r_m3_m3 __attribute__ ((aligned(32)));
static __m256i psi_r_m3_m1 __attribute__ ((aligned(32)));
static __m256i psi_r_m3_p1 __attribute__ ((aligned(32)));
static __m256i psi_r_m3_p3 __attribute__ ((aligned(32)));
static __m256i psi_r_m3_p5 __attribute__ ((aligned(32)));
static __m256i psi_r_m3_p7 __attribute__ ((aligned(32)));
static __m256i psi_r_m1_m7 __attribute__ ((aligned(32)));
static __m256i psi_r_m1_m5 __attribute__ ((aligned(32)));
static __m256i psi_r_m1_m3 __attribute__ ((aligned(32)));
static __m256i psi_r_m1_m1 __attribute__ ((aligned(32)));
static __m256i psi_r_m1_p1 __attribute__ ((aligned(32)));
static __m256i psi_r_m1_p3 __attribute__ ((aligned(32)));
static __m256i psi_r_m1_p5 __attribute__ ((aligned(32)));
static __m256i psi_r_m1_p7 __attribute__ ((aligned(32)));
static __m256i psi_r_p1_m7 __attribute__ ((aligned(32)));
static __m256i psi_r_p1_m5 __attribute__ ((aligned(32)));
static __m256i psi_r_p1_m3 __attribute__ ((aligned(32)));
static __m256i psi_r_p1_m1 __attribute__ ((aligned(32)));
static __m256i psi_r_p1_p1 __attribute__ ((aligned(32)));
static __m256i psi_r_p1_p3 __attribute__ ((aligned(32)));
static __m256i psi_r_p1_p5 __attribute__ ((aligned(32)));
static __m256i psi_r_p1_p7 __attribute__ ((aligned(32)));
static __m256i psi_r_p3_m7 __attribute__ ((aligned(32)));
static __m256i psi_r_p3_m5 __attribute__ ((aligned(32)));
static __m256i psi_r_p3_m3 __attribute__ ((aligned(32)));
static __m256i psi_r_p3_m1 __attribute__ ((aligned(32)));
static __m256i psi_r_p3_p1 __attribute__ ((aligned(32)));
static __m256i psi_r_p3_p3 __attribute__ ((aligned(32)));
static __m256i psi_r_p3_p5 __attribute__ ((aligned(32)));
static __m256i psi_r_p3_p7 __attribute__ ((aligned(32)));
static __m256i psi_r_p5_m7 __attribute__ ((aligned(32)));
static __m256i psi_r_p5_m5 __attribute__ ((aligned(32)));
static __m256i psi_r_p5_m3 __attribute__ ((aligned(32)));
static __m256i psi_r_p5_m1 __attribute__ ((aligned(32)));
static __m256i psi_r_p5_p1 __attribute__ ((aligned(32)));
static __m256i psi_r_p5_p3 __attribute__ ((aligned(32)));
static __m256i psi_r_p5_p5 __attribute__ ((aligned(32)));
static __m256i psi_r_p5_p7 __attribute__ ((aligned(32)));
static __m256i psi_r_p7_m7 __attribute__ ((aligned(32)));
static __m256i psi_r_p7_m5 __attribute__ ((aligned(32)));
static __m256i psi_r_p7_m3 __attribute__ ((aligned(32)));
static __m256i psi_r_p7_m1 __attribute__ ((aligned(32)));
static __m256i psi_r_p7_p1 __attribute__ ((aligned(32)));
static __m256i psi_r_p7_p3 __attribute__ ((aligned(32)));
static __m256i psi_r_p7_p5 __attribute__ ((aligned(32)));
static __m256i psi_r_p7_p7 __attribute__ ((aligned(32)));

static __m256i psi_i_m7_m7 __attribute__ ((aligned(32)));
static __m256i psi_i_m7_m5 __attribute__ ((aligned(32)));
static __m256i psi_i_m7_m3 __attribute__ ((aligned(32)));
static __m256i psi_i_m7_m1 __attribute__ ((aligned(32)));
static __m256i psi_i_m7_p1 __attribute__ ((aligned(32)));
static __m256i psi_i_m7_p3 __attribute__ ((aligned(32)));
static __m256i psi_i_m7_p5 __attribute__ ((aligned(32)));
static __m256i psi_i_m7_p7 __attribute__ ((aligned(32)));
static __m256i psi_i_m5_m7 __attribute__ ((aligned(32)));
static __m256i psi_i_m5_m5 __attribute__ ((aligned(32)));
static __m256i psi_i_m5_m3 __attribute__ ((aligned(32)));
static __m256i psi_i_m5_m1 __attribute__ ((aligned(32)));
static __m256i psi_i_m5_p1 __attribute__ ((aligned(32)));
static __m256i psi_i_m5_p3 __attribute__ ((aligned(32)));
static __m256i psi_i_m5_p5 __attribute__ ((aligned(32)));
static __m256i psi_i_m5_p7 __attribute__ ((aligned(32)));
static __m256i psi_i_m3_m7 __attribute__ ((aligned(32)));
static __m256i psi_i_m3_m5 __attribute__ ((aligned(32)));
static __m256i psi_i_m3_m3 __attribute__ ((aligned(32)));
static __m256i psi_i_m3_m1 __attribute__ ((aligned(32)));
static __m256i psi_i_m3_p1 __attribute__ ((aligned(32)));
static __m256i psi_i_m3_p3 __attribute__ ((aligned(32)));
static __m256i psi_i_m3_p5 __attribute__ ((aligned(32)));
static __m256i psi_i_m3_p7 __attribute__ ((aligned(32)));
static __m256i psi_i_m1_m7 __attribute__ ((aligned(32)));
static __m256i psi_i_m1_m5 __attribute__ ((aligned(32)));
static __m256i psi_i_m1_m3 __attribute__ ((aligned(32)));
static __m256i psi_i_m1_m1 __attribute__ ((aligned(32)));
static __m256i psi_i_m1_p1 __attribute__ ((aligned(32)));
static __m256i psi_i_m1_p3 __attribute__ ((aligned(32)));
static __m256i psi_i_m1_p5 __attribute__ ((aligned(32)));
static __m256i psi_i_m1_p7 __attribute__ ((aligned(32)));
static __m256i psi_i_p1_m7 __attribute__ ((aligned(32)));
static __m256i psi_i_p1_m5 __attribute__ ((aligned(32)));
static __m256i psi_i_p1_m3 __attribute__ ((aligned(32)));
static __m256i psi_i_p1_m1 __attribute__ ((aligned(32)));
static __m256i psi_i_p1_p1 __attribute__ ((aligned(32)));
static __m256i psi_i_p1_p3 __attribute__ ((aligned(32)));
static __m256i psi_i_p1_p5 __attribute__ ((aligned(32)));
static __m256i psi_i_p1_p7 __attribute__ ((aligned(32)));
static __m256i psi_i_p3_m7 __attribute__ ((aligned(32)));
static __m256i psi_i_p3_m5 __attribute__ ((aligned(32)));
static __m256i psi_i_p3_m3 __attribute__ ((aligned(32)));
static __m256i psi_i_p3_m1 __attribute__ ((aligned(32)));
static __m256i psi_i_p3_p1 __attribute__ ((aligned(32)));
static __m256i psi_i_p3_p3 __attribute__ ((aligned(32)));
static __m256i psi_i_p3_p5 __attribute__ ((aligned(32)));
static __m256i psi_i_p3_p7 __attribute__ ((aligned(32)));
static __m256i psi_i_p5_m7 __attribute__ ((aligned(32)));
static __m256i psi_i_p5_m5 __attribute__ ((aligned(32)));
static __m256i psi_i_p5_m3 __attribute__ ((aligned(32)));
static __m256i psi_i_p5_m1 __attribute__ ((aligned(32)));
static __m256i psi_i_p5_p1 __attribute__ ((aligned(32)));
static __m256i psi_i_p5_p3 __attribute__ ((aligned(32)));
static __m256i psi_i_p5_p5 __attribute__ ((aligned(32)));
static __m256i psi_i_p5_p7 __attribute__ ((aligned(32)));
static __m256i psi_i_p7_m7 __attribute__ ((aligned(32)));
static __m256i psi_i_p7_m5 __attribute__ ((aligned(32)));
static __m256i psi_i_p7_m3 __attribute__ ((aligned(32)));
static __m256i psi_i_p7_m1 __attribute__ ((aligned(32)));
static __m256i psi_i_p7_p1 __attribute__ ((aligned(32)));
static __m256i psi_i_p7_p3 __attribute__ ((aligned(32)));
static __m256i psi_i_p7_p5 __attribute__ ((aligned(32)));
static __m256i psi_i_p7_p7 __attribute__ ((aligned(32)));

static __m256i a_r_m7_m7 __attribute__ ((aligned(32)));
static __m256i a_r_m7_m5 __attribute__ ((aligned(32)));
static __m256i a_r_m7_m3 __attribute__ ((aligned(32)));
static __m256i a_r_m7_m1 __attribute__ ((aligned(32)));
static __m256i a_r_m7_p1 __attribute__ ((aligned(32)));
static __m256i a_r_m7_p3 __attribute__ ((aligned(32)));
static __m256i a_r_m7_p5 __attribute__ ((aligned(32)));
static __m256i a_r_m7_p7 __attribute__ ((aligned(32)));
static __m256i a_r_m5_m7 __attribute__ ((aligned(32)));
static __m256i a_r_m5_m5 __attribute__ ((aligned(32)));
static __m256i a_r_m5_m3 __attribute__ ((aligned(32)));
static __m256i a_r_m5_m1 __attribute__ ((aligned(32)));
static __m256i a_r_m5_p1 __attribute__ ((aligned(32)));
static __m256i a_r_m5_p3 __attribute__ ((aligned(32)));
static __m256i a_r_m5_p5 __attribute__ ((aligned(32)));
static __m256i a_r_m5_p7 __attribute__ ((aligned(32)));
static __m256i a_r_m3_m7 __attribute__ ((aligned(32)));
static __m256i a_r_m3_m5 __attribute__ ((aligned(32)));
static __m256i a_r_m3_m3 __attribute__ ((aligned(32)));
static __m256i a_r_m3_m1 __attribute__ ((aligned(32)));
static __m256i a_r_m3_p1 __attribute__ ((aligned(32)));
static __m256i a_r_m3_p3 __attribute__ ((aligned(32)));
static __m256i a_r_m3_p5 __attribute__ ((aligned(32)));
static __m256i a_r_m3_p7 __attribute__ ((aligned(32)));
static __m256i a_r_m1_m7 __attribute__ ((aligned(32)));
static __m256i a_r_m1_m5 __attribute__ ((aligned(32)));
static __m256i a_r_m1_m3 __attribute__ ((aligned(32)));
static __m256i a_r_m1_m1 __attribute__ ((aligned(32)));
static __m256i a_r_m1_p1 __attribute__ ((aligned(32)));
static __m256i a_r_m1_p3 __attribute__ ((aligned(32)));
static __m256i a_r_m1_p5 __attribute__ ((aligned(32)));
static __m256i a_r_m1_p7 __attribute__ ((aligned(32)));
static __m256i a_r_p1_m7 __attribute__ ((aligned(32)));
static __m256i a_r_p1_m5 __attribute__ ((aligned(32)));
static __m256i a_r_p1_m3 __attribute__ ((aligned(32)));
static __m256i a_r_p1_m1 __attribute__ ((aligned(32)));
static __m256i a_r_p1_p1 __attribute__ ((aligned(32)));
static __m256i a_r_p1_p3 __attribute__ ((aligned(32)));
static __m256i a_r_p1_p5 __attribute__ ((aligned(32)));
static __m256i a_r_p1_p7 __attribute__ ((aligned(32)));
static __m256i a_r_p3_m7 __attribute__ ((aligned(32)));
static __m256i a_r_p3_m5 __attribute__ ((aligned(32)));
static __m256i a_r_p3_m3 __attribute__ ((aligned(32)));
static __m256i a_r_p3_m1 __attribute__ ((aligned(32)));
static __m256i a_r_p3_p1 __attribute__ ((aligned(32)));
static __m256i a_r_p3_p3 __attribute__ ((aligned(32)));
static __m256i a_r_p3_p5 __attribute__ ((aligned(32)));
static __m256i a_r_p3_p7 __attribute__ ((aligned(32)));
static __m256i a_r_p5_m7 __attribute__ ((aligned(32)));
static __m256i a_r_p5_m5 __attribute__ ((aligned(32)));
static __m256i a_r_p5_m3 __attribute__ ((aligned(32)));
static __m256i a_r_p5_m1 __attribute__ ((aligned(32)));
static __m256i a_r_p5_p1 __attribute__ ((aligned(32)));
static __m256i a_r_p5_p3 __attribute__ ((aligned(32)));
static __m256i a_r_p5_p5 __attribute__ ((aligned(32)));
static __m256i a_r_p5_p7 __attribute__ ((aligned(32)));
static __m256i a_r_p7_m7 __attribute__ ((aligned(32)));
static __m256i a_r_p7_m5 __attribute__ ((aligned(32)));
static __m256i a_r_p7_m3 __attribute__ ((aligned(32)));
static __m256i a_r_p7_m1 __attribute__ ((aligned(32)));
static __m256i a_r_p7_p1 __attribute__ ((aligned(32)));
static __m256i a_r_p7_p3 __attribute__ ((aligned(32)));
static __m256i a_r_p7_p5 __attribute__ ((aligned(32)));
static __m256i a_r_p7_p7 __attribute__ ((aligned(32)));

static __m256i a_i_m7_m7 __attribute__ ((aligned(32)));
static __m256i a_i_m7_m5 __attribute__ ((aligned(32)));
static __m256i a_i_m7_m3 __attribute__ ((aligned(32)));
static __m256i a_i_m7_m1 __attribute__ ((aligned(32)));
static __m256i a_i_m7_p1 __attribute__ ((aligned(32)));
static __m256i a_i_m7_p3 __attribute__ ((aligned(32)));
static __m256i a_i_m7_p5 __attribute__ ((aligned(32)));
static __m256i a_i_m7_p7 __attribute__ ((aligned(32)));
static __m256i a_i_m5_m7 __attribute__ ((aligned(32)));
static __m256i a_i_m5_m5 __attribute__ ((aligned(32)));
static __m256i a_i_m5_m3 __attribute__ ((aligned(32)));
static __m256i a_i_m5_m1 __attribute__ ((aligned(32)));
static __m256i a_i_m5_p1 __attribute__ ((aligned(32)));
static __m256i a_i_m5_p3 __attribute__ ((aligned(32)));
static __m256i a_i_m5_p5 __attribute__ ((aligned(32)));
static __m256i a_i_m5_p7 __attribute__ ((aligned(32)));
static __m256i a_i_m3_m7 __attribute__ ((aligned(32)));
static __m256i a_i_m3_m5 __attribute__ ((aligned(32)));
static __m256i a_i_m3_m3 __attribute__ ((aligned(32)));
static __m256i a_i_m3_m1 __attribute__ ((aligned(32)));
static __m256i a_i_m3_p1 __attribute__ ((aligned(32)));
static __m256i a_i_m3_p3 __attribute__ ((aligned(32)));
static __m256i a_i_m3_p5 __attribute__ ((aligned(32)));
static __m256i a_i_m3_p7 __attribute__ ((aligned(32)));
static __m256i a_i_m1_m7 __attribute__ ((aligned(32)));
static __m256i a_i_m1_m5 __attribute__ ((aligned(32)));
static __m256i a_i_m1_m3 __attribute__ ((aligned(32)));
static __m256i a_i_m1_m1 __attribute__ ((aligned(32)));
static __m256i a_i_m1_p1 __attribute__ ((aligned(32)));
static __m256i a_i_m1_p3 __attribute__ ((aligned(32)));
static __m256i a_i_m1_p5 __attribute__ ((aligned(32)));
static __m256i a_i_m1_p7 __attribute__ ((aligned(32)));
static __m256i a_i_p1_m7 __attribute__ ((aligned(32)));
static __m256i a_i_p1_m5 __attribute__ ((aligned(32)));
static __m256i a_i_p1_m3 __attribute__ ((aligned(32)));
static __m256i a_i_p1_m1 __attribute__ ((aligned(32)));
static __m256i a_i_p1_p1 __attribute__ ((aligned(32)));
static __m256i a_i_p1_p3 __attribute__ ((aligned(32)));
static __m256i a_i_p1_p5 __attribute__ ((aligned(32)));
static __m256i a_i_p1_p7 __attribute__ ((aligned(32)));
static __m256i a_i_p3_m7 __attribute__ ((aligned(32)));
static __m256i a_i_p3_m5 __attribute__ ((aligned(32)));
static __m256i a_i_p3_m3 __attribute__ ((aligned(32)));
static __m256i a_i_p3_m1 __attribute__ ((aligned(32)));
static __m256i a_i_p3_p1 __attribute__ ((aligned(32)));
static __m256i a_i_p3_p3 __attribute__ ((aligned(32)));
static __m256i a_i_p3_p5 __attribute__ ((aligned(32)));
static __m256i a_i_p3_p7 __attribute__ ((aligned(32)));
static __m256i a_i_p5_m7 __attribute__ ((aligned(32)));
static __m256i a_i_p5_m5 __attribute__ ((aligned(32)));
static __m256i a_i_p5_m3 __attribute__ ((aligned(32)));
static __m256i a_i_p5_m1 __attribute__ ((aligned(32)));
static __m256i a_i_p5_p1 __attribute__ ((aligned(32)));
static __m256i a_i_p5_p3 __attribute__ ((aligned(32)));
static __m256i a_i_p5_p5 __attribute__ ((aligned(32)));
static __m256i a_i_p5_p7 __attribute__ ((aligned(32)));
static __m256i a_i_p7_m7 __attribute__ ((aligned(32)));
static __m256i a_i_p7_m5 __attribute__ ((aligned(32)));
static __m256i a_i_p7_m3 __attribute__ ((aligned(32)));
static __m256i a_i_p7_m1 __attribute__ ((aligned(32)));
static __m256i a_i_p7_p1 __attribute__ ((aligned(32)));
static __m256i a_i_p7_p3 __attribute__ ((aligned(32)));
static __m256i a_i_p7_p5 __attribute__ ((aligned(32)));
static __m256i a_i_p7_p7 __attribute__ ((aligned(32)));

static __m256i psi_a_m7_m7 __attribute__ ((aligned(32)));
static __m256i psi_a_m7_m5 __attribute__ ((aligned(32)));
static __m256i psi_a_m7_m3 __attribute__ ((aligned(32)));
static __m256i psi_a_m7_m1 __attribute__ ((aligned(32)));
static __m256i psi_a_m7_p1 __attribute__ ((aligned(32)));
static __m256i psi_a_m7_p3 __attribute__ ((aligned(32)));
static __m256i psi_a_m7_p5 __attribute__ ((aligned(32)));
static __m256i psi_a_m7_p7 __attribute__ ((aligned(32)));
static __m256i psi_a_m5_m7 __attribute__ ((aligned(32)));
static __m256i psi_a_m5_m5 __attribute__ ((aligned(32)));
static __m256i psi_a_m5_m3 __attribute__ ((aligned(32)));
static __m256i psi_a_m5_m1 __attribute__ ((aligned(32)));
static __m256i psi_a_m5_p1 __attribute__ ((aligned(32)));
static __m256i psi_a_m5_p3 __attribute__ ((aligned(32)));
static __m256i psi_a_m5_p5 __attribute__ ((aligned(32)));
static __m256i psi_a_m5_p7 __attribute__ ((aligned(32)));
static __m256i psi_a_m3_m7 __attribute__ ((aligned(32)));
static __m256i psi_a_m3_m5 __attribute__ ((aligned(32)));
static __m256i psi_a_m3_m3 __attribute__ ((aligned(32)));
static __m256i psi_a_m3_m1 __attribute__ ((aligned(32)));
static __m256i psi_a_m3_p1 __attribute__ ((aligned(32)));
static __m256i psi_a_m3_p3 __attribute__ ((aligned(32)));
static __m256i psi_a_m3_p5 __attribute__ ((aligned(32)));
static __m256i psi_a_m3_p7 __attribute__ ((aligned(32)));
static __m256i psi_a_m1_m7 __attribute__ ((aligned(32)));
static __m256i psi_a_m1_m5 __attribute__ ((aligned(32)));
static __m256i psi_a_m1_m3 __attribute__ ((aligned(32)));
static __m256i psi_a_m1_m1 __attribute__ ((aligned(32)));
static __m256i psi_a_m1_p1 __attribute__ ((aligned(32)));
static __m256i psi_a_m1_p3 __attribute__ ((aligned(32)));
static __m256i psi_a_m1_p5 __attribute__ ((aligned(32)));
static __m256i psi_a_m1_p7 __attribute__ ((aligned(32)));
static __m256i psi_a_p1_m7 __attribute__ ((aligned(32)));
static __m256i psi_a_p1_m5 __attribute__ ((aligned(32)));
static __m256i psi_a_p1_m3 __attribute__ ((aligned(32)));
static __m256i psi_a_p1_m1 __attribute__ ((aligned(32)));
static __m256i psi_a_p1_p1 __attribute__ ((aligned(32)));
static __m256i psi_a_p1_p3 __attribute__ ((aligned(32)));
static __m256i psi_a_p1_p5 __attribute__ ((aligned(32)));
static __m256i psi_a_p1_p7 __attribute__ ((aligned(32)));
static __m256i psi_a_p3_m7 __attribute__ ((aligned(32)));
static __m256i psi_a_p3_m5 __attribute__ ((aligned(32)));
static __m256i psi_a_p3_m3 __attribute__ ((aligned(32)));
static __m256i psi_a_p3_m1 __attribute__ ((aligned(32)));
static __m256i psi_a_p3_p1 __attribute__ ((aligned(32)));
static __m256i psi_a_p3_p3 __attribute__ ((aligned(32)));
static __m256i psi_a_p3_p5 __attribute__ ((aligned(32)));
static __m256i psi_a_p3_p7 __attribute__ ((aligned(32)));
static __m256i psi_a_p5_m7 __attribute__ ((aligned(32)));
static __m256i psi_a_p5_m5 __attribute__ ((aligned(32)));
static __m256i psi_a_p5_m3 __attribute__ ((aligned(32)));
static __m256i psi_a_p5_m1 __attribute__ ((aligned(32)));
static __m256i psi_a_p5_p1 __attribute__ ((aligned(32)));
static __m256i psi_a_p5_p3 __attribute__ ((aligned(32)));
static __m256i psi_a_p5_p5 __attribute__ ((aligned(32)));
static __m256i psi_a_p5_p7 __attribute__ ((aligned(32)));
static __m256i psi_a_p7_m7 __attribute__ ((aligned(32)));
static __m256i psi_a_p7_m5 __attribute__ ((aligned(32)));
static __m256i psi_a_p7_m3 __attribute__ ((aligned(32)));
static __m256i psi_a_p7_m1 __attribute__ ((aligned(32)));
static __m256i psi_a_p7_p1 __attribute__ ((aligned(32)));
static __m256i psi_a_p7_p3 __attribute__ ((aligned(32)));
static __m256i psi_a_p7_p5 __attribute__ ((aligned(32)));
static __m256i psi_a_p7_p7 __attribute__ ((aligned(32)));

static __m256i a_sq_m7_m7 __attribute__ ((aligned(32)));
static __m256i a_sq_m7_m5 __attribute__ ((aligned(32)));
static __m256i a_sq_m7_m3 __attribute__ ((aligned(32)));
static __m256i a_sq_m7_m1 __attribute__ ((aligned(32)));
static __m256i a_sq_m7_p1 __attribute__ ((aligned(32)));
static __m256i a_sq_m7_p3 __attribute__ ((aligned(32)));
static __m256i a_sq_m7_p5 __attribute__ ((aligned(32)));
static __m256i a_sq_m7_p7 __attribute__ ((aligned(32)));
static __m256i a_sq_m5_m7 __attribute__ ((aligned(32)));
static __m256i a_sq_m5_m5 __attribute__ ((aligned(32)));
static __m256i a_sq_m5_m3 __attribute__ ((aligned(32)));
static __m256i a_sq_m5_m1 __attribute__ ((aligned(32)));
static __m256i a_sq_m5_p1 __attribute__ ((aligned(32)));
static __m256i a_sq_m5_p3 __attribute__ ((aligned(32)));
static __m256i a_sq_m5_p5 __attribute__ ((aligned(32)));
static __m256i a_sq_m5_p7 __attribute__ ((aligned(32)));
static __m256i a_sq_m3_m7 __attribute__ ((aligned(32)));
static __m256i a_sq_m3_m5 __attribute__ ((aligned(32)));
static __m256i a_sq_m3_m3 __attribute__ ((aligned(32)));
static __m256i a_sq_m3_m1 __attribute__ ((aligned(32)));
static __m256i a_sq_m3_p1 __attribute__ ((aligned(32)));
static __m256i a_sq_m3_p3 __attribute__ ((aligned(32)));
static __m256i a_sq_m3_p5 __attribute__ ((aligned(32)));
static __m256i a_sq_m3_p7 __attribute__ ((aligned(32)));
static __m256i a_sq_m1_m7 __attribute__ ((aligned(32)));
static __m256i a_sq_m1_m5 __attribute__ ((aligned(32)));
static __m256i a_sq_m1_m3 __attribute__ ((aligned(32)));
static __m256i a_sq_m1_m1 __attribute__ ((aligned(32)));
static __m256i a_sq_m1_p1 __attribute__ ((aligned(32)));
static __m256i a_sq_m1_p3 __attribute__ ((aligned(32)));
static __m256i a_sq_m1_p5 __attribute__ ((aligned(32)));
static __m256i a_sq_m1_p7 __attribute__ ((aligned(32)));
static __m256i a_sq_p1_m7 __attribute__ ((aligned(32)));
static __m256i a_sq_p1_m5 __attribute__ ((aligned(32)));
static __m256i a_sq_p1_m3 __attribute__ ((aligned(32)));
static __m256i a_sq_p1_m1 __attribute__ ((aligned(32)));
static __m256i a_sq_p1_p1 __attribute__ ((aligned(32)));
static __m256i a_sq_p1_p3 __attribute__ ((aligned(32)));
static __m256i a_sq_p1_p5 __attribute__ ((aligned(32)));
static __m256i a_sq_p1_p7 __attribute__ ((aligned(32)));
static __m256i a_sq_p3_m7 __attribute__ ((aligned(32)));
static __m256i a_sq_p3_m5 __attribute__ ((aligned(32)));
static __m256i a_sq_p3_m3 __attribute__ ((aligned(32)));
static __m256i a_sq_p3_m1 __attribute__ ((aligned(32)));
static __m256i a_sq_p3_p1 __attribute__ ((aligned(32)));
static __m256i a_sq_p3_p3 __attribute__ ((aligned(32)));
static __m256i a_sq_p3_p5 __attribute__ ((aligned(32)));
static __m256i a_sq_p3_p7 __attribute__ ((aligned(32)));
static __m256i a_sq_p5_m7 __attribute__ ((aligned(32)));
static __m256i a_sq_p5_m5 __attribute__ ((aligned(32)));
static __m256i a_sq_p5_m3 __attribute__ ((aligned(32)));
static __m256i a_sq_p5_m1 __attribute__ ((aligned(32)));
static __m256i a_sq_p5_p1 __attribute__ ((aligned(32)));
static __m256i a_sq_p5_p3 __attribute__ ((aligned(32)));
static __m256i a_sq_p5_p5 __attribute__ ((aligned(32)));
static __m256i a_sq_p5_p7 __attribute__ ((aligned(32)));
static __m256i a_sq_p7_m7 __attribute__ ((aligned(32)));
static __m256i a_sq_p7_m5 __attribute__ ((aligned(32)));
static __m256i a_sq_p7_m3 __attribute__ ((aligned(32)));
static __m256i a_sq_p7_m1 __attribute__ ((aligned(32)));
static __m256i a_sq_p7_p1 __attribute__ ((aligned(32)));
static __m256i a_sq_p7_p3 __attribute__ ((aligned(32)));
static __m256i a_sq_p7_p5 __attribute__ ((aligned(32)));
static __m256i a_sq_p7_p7 __attribute__ ((aligned(32)));

static __m256i bit_met_m7_m7 __attribute__ ((aligned(32)));
static __m256i bit_met_m7_m5 __attribute__ ((aligned(32)));
static __m256i bit_met_m7_m3 __attribute__ ((aligned(32)));
static __m256i bit_met_m7_m1 __attribute__ ((aligned(32)));
static __m256i bit_met_m7_p1 __attribute__ ((aligned(32)));
static __m256i bit_met_m7_p3 __attribute__ ((aligned(32)));
static __m256i bit_met_m7_p5 __attribute__ ((aligned(32)));
static __m256i bit_met_m7_p7 __attribute__ ((aligned(32)));
static __m256i bit_met_m5_m7 __attribute__ ((aligned(32)));
static __m256i bit_met_m5_m5 __attribute__ ((aligned(32)));
static __m256i bit_met_m5_m3 __attribute__ ((aligned(32)));
static __m256i bit_met_m5_m1 __attribute__ ((aligned(32)));
static __m256i bit_met_m5_p1 __attribute__ ((aligned(32)));
static __m256i bit_met_m5_p3 __attribute__ ((aligned(32)));
static __m256i bit_met_m5_p5 __attribute__ ((aligned(32)));
static __m256i bit_met_m5_p7 __attribute__ ((aligned(32)));
static __m256i bit_met_m3_m7 __attribute__ ((aligned(32)));
static __m256i bit_met_m3_m5 __attribute__ ((aligned(32)));
static __m256i bit_met_m3_m3 __attribute__ ((aligned(32)));
static __m256i bit_met_m3_m1 __attribute__ ((aligned(32)));
static __m256i bit_met_m3_p1 __attribute__ ((aligned(32)));
static __m256i bit_met_m3_p3 __attribute__ ((aligned(32)));
static __m256i bit_met_m3_p5 __attribute__ ((aligned(32)));
static __m256i bit_met_m3_p7 __attribute__ ((aligned(32)));
static __m256i bit_met_m1_m7 __attribute__ ((aligned(32)));
static __m256i bit_met_m1_m5 __attribute__ ((aligned(32)));
static __m256i bit_met_m1_m3 __attribute__ ((aligned(32)));
static __m256i bit_met_m1_m1 __attribute__ ((aligned(32)));
static __m256i bit_met_m1_p1 __attribute__ ((aligned(32)));
static __m256i bit_met_m1_p3 __attribute__ ((aligned(32)));
static __m256i bit_met_m1_p5 __attribute__ ((aligned(32)));
static __m256i bit_met_m1_p7 __attribute__ ((aligned(32)));
static __m256i bit_met_p1_m7 __attribute__ ((aligned(32)));
static __m256i bit_met_p1_m5 __attribute__ ((aligned(32)));
static __m256i bit_met_p1_m3 __attribute__ ((aligned(32)));
static __m256i bit_met_p1_m1 __attribute__ ((aligned(32)));
static __m256i bit_met_p1_p1 __attribute__ ((aligned(32)));
static __m256i bit_met_p1_p3 __attribute__ ((aligned(32)));
static __m256i bit_met_p1_p5 __attribute__ ((aligned(32)));
static __m256i bit_met_p1_p7 __attribute__ ((aligned(32)));
static __m256i bit_met_p3_m7 __attribute__ ((aligned(32)));
static __m256i bit_met_p3_m5 __attribute__ ((aligned(32)));
static __m256i bit_met_p3_m3 __attribute__ ((aligned(32)));
static __m256i bit_met_p3_m1 __attribute__ ((aligned(32)));
static __m256i bit_met_p3_p1 __attribute__ ((aligned(32)));
static __m256i bit_met_p3_p3 __attribute__ ((aligned(32)));
static __m256i bit_met_p3_p5 __attribute__ ((aligned(32)));
static __m256i bit_met_p3_p7 __attribute__ ((aligned(32)));
static __m256i bit_met_p5_m7 __attribute__ ((aligned(32)));
static __m256i bit_met_p5_m5 __attribute__ ((aligned(32)));
static __m256i bit_met_p5_m3 __attribute__ ((aligned(32)));
static __m256i bit_met_p5_m1 __attribute__ ((aligned(32)));
static __m256i bit_met_p5_p1 __attribute__ ((aligned(32)));
static __m256i bit_met_p5_p3 __attribute__ ((aligned(32)));
static __m256i bit_met_p5_p5 __attribute__ ((aligned(32)));
static __m256i bit_met_p5_p7 __attribute__ ((aligned(32)));
static __m256i bit_met_p7_m7 __attribute__ ((aligned(32)));
static __m256i bit_met_p7_m5 __attribute__ ((aligned(32)));
static __m256i bit_met_p7_m3 __attribute__ ((aligned(32)));
static __m256i bit_met_p7_m1 __attribute__ ((aligned(32)));
static __m256i bit_met_p7_p1 __attribute__ ((aligned(32)));
static __m256i bit_met_p7_p3 __attribute__ ((aligned(32)));
static __m256i bit_met_p7_p5 __attribute__ ((aligned(32)));
static __m256i bit_met_p7_p7 __attribute__ ((aligned(32)));

static __m256i  y0_p_1_1 __attribute__ ((aligned(32)));
static __m256i  y0_p_1_3 __attribute__ ((aligned(32)));
static __m256i  y0_p_1_5 __attribute__ ((aligned(32)));
static __m256i  y0_p_1_7 __attribute__ ((aligned(32)));
static __m256i  y0_p_3_1 __attribute__ ((aligned(32)));
static __m256i  y0_p_3_3 __attribute__ ((aligned(32)));
static __m256i  y0_p_3_5 __attribute__ ((aligned(32)));
static __m256i  y0_p_3_7 __attribute__ ((aligned(32)));
static __m256i  y0_p_5_1 __attribute__ ((aligned(32)));
static __m256i  y0_p_5_3 __attribute__ ((aligned(32)));
static __m256i  y0_p_5_5 __attribute__ ((aligned(32)));
static __m256i  y0_p_5_7 __attribute__ ((aligned(32)));
static __m256i  y0_p_7_1 __attribute__ ((aligned(32)));
static __m256i  y0_p_7_3 __attribute__ ((aligned(32)));
static __m256i  y0_p_7_5 __attribute__ ((aligned(32)));
static __m256i  y0_p_7_7 __attribute__ ((aligned(32)));
static __m256i  y0_m_1_1 __attribute__ ((aligned(32)));
static __m256i  y0_m_1_3 __attribute__ ((aligned(32)));
static __m256i  y0_m_1_5 __attribute__ ((aligned(32)));
static __m256i  y0_m_1_7 __attribute__ ((aligned(32)));
static __m256i  y0_m_3_1 __attribute__ ((aligned(32)));
static __m256i  y0_m_3_3 __attribute__ ((aligned(32)));
static __m256i  y0_m_3_5 __attribute__ ((aligned(32)));
static __m256i  y0_m_3_7 __attribute__ ((aligned(32)));
static __m256i  y0_m_5_1 __attribute__ ((aligned(32)));
static __m256i  y0_m_5_3 __attribute__ ((aligned(32)));
static __m256i  y0_m_5_5 __attribute__ ((aligned(32)));
static __m256i  y0_m_5_7 __attribute__ ((aligned(32)));
static __m256i  y0_m_7_1 __attribute__ ((aligned(32)));
static __m256i  y0_m_7_3 __attribute__ ((aligned(32)));
static __m256i  y0_m_7_5 __attribute__ ((aligned(32)));
static __m256i  y0_m_7_7 __attribute__ ((aligned(32)));

static __m256i  xmm0 __attribute__ ((aligned(32)));
static __m256i  xmm1 __attribute__ ((aligned(32)));
static __m256i  xmm2 __attribute__ ((aligned(32)));
static __m256i  xmm3 __attribute__ ((aligned(32)));
static __m256i  xmm4 __attribute__ ((aligned(32)));
static __m256i  xmm5 __attribute__ ((aligned(32)));
static __m256i  xmm6 __attribute__ ((aligned(32)));
static __m256i  xmm7 __attribute__ ((aligned(32)));
static __m256i  xmm8 __attribute__ ((aligned(32)));

static __m256i  y0r __attribute__ ((aligned(32)));
static __m256i  y0i __attribute__ ((aligned(32)));
static __m256i  y1r __attribute__ ((aligned(32)));
static __m256i  y1i __attribute__ ((aligned(32)));
static __m256i  y2r __attribute__ ((aligned(32)));
static __m256i  y2i __attribute__ ((aligned(32)));

static __m256i  logmax_num_re0 __attribute__ ((aligned(32)));
static __m256i  logmax_den_re0 __attribute__ ((aligned(32)));

static __m256i tmp_result  __attribute__ ((aligned(32)));
static __m256i tmp_result2 __attribute__ ((aligned(32)));
static __m256i tmp_result3 __attribute__ ((aligned(32)));
static __m256i tmp_result4 __attribute__ ((aligned(32)));

//==============================================================================================
// Auxiliary Makros

// calculate interference magnitude
#define interference_abs_epi16(psi,int_ch_mag,int_mag,c1,c2) tmp_result = _mm256_cmpgt_epi16(int_ch_mag,psi); tmp_result2 = _mm256_xor_si256(tmp_result,(*(__m256i*)&ones256[0])); tmp_result = _mm256_and_si256(tmp_result,c1); tmp_result2 = _mm256_and_si256(tmp_result2,c2); int_mag = _mm256_or_si256(tmp_result,tmp_result2);

// calculate interference magnitude
// tmp_result = ones in shorts corr. to interval 2<=x<=4, tmp_result2 interval < 2, tmp_result3 interval 4<x<6 and tmp_result4 interval x>6
#define interference_abs_64qam_epi16(psi,int_ch_mag,int_two_ch_mag,int_three_ch_mag,a,c1,c3,c5,c7) tmp_result = _mm256_cmpgt_epi16(int_two_ch_mag,psi); tmp_result3 = _mm256_xor_si256(tmp_result,(*(__m256i*)&ones256[0])); tmp_result2 = _mm256_cmpgt_epi16(int_ch_mag,psi); tmp_result = _mm256_xor_si256(tmp_result,tmp_result2); tmp_result4 = _mm256_cmpgt_epi16(psi,int_three_ch_mag); tmp_result3 = _mm256_xor_si256(tmp_result3,tmp_result4); tmp_result = _mm256_and_si256(tmp_result,c3); tmp_result2 = _mm256_and_si256(tmp_result2,c1); tmp_result3 = _mm256_and_si256(tmp_result3,c5); tmp_result4 = _mm256_and_si256(tmp_result4,c7); tmp_result = _mm256_or_si256(tmp_result,tmp_result2); tmp_result3 = _mm256_or_si256(tmp_result3,tmp_result4); a = _mm256_or_si256(tmp_result,tmp_result3);

// calculates psi_a = psi_r*a_r + psi_i*a_i
#define prodsum_psi_a_epi16(psi_r,a_r,psi_i,a_i,psi_a) tmp_result = _mm256_mulhi_epi16(psi_r,a_r); tmp_result = _mm256_slli_epi16(tmp_result,1); tmp_result2 = _mm256_mulhi_epi16(psi_i,a_i); tmp_result2 = _mm256_slli_epi16(tmp_result2,1); psi_a = _mm256_adds_epi16(tmp_result,tmp_result2);

// calculates a_sq = int_ch_mag*(a_r^2 + a_i^2)*scale_factor
#define square_a_epi16(a_r,a_i,int_ch_mag,scale_factor,a_sq) tmp_result = _mm256_mulhi_epi16(a_r,a_r); tmp_result = _mm256_slli_epi16(tmp_result,1); tmp_result = _mm256_mulhi_epi16(tmp_result,scale_factor); tmp_result = _mm256_slli_epi16(tmp_result,1); tmp_result = _mm256_mulhi_epi16(tmp_result,int_ch_mag); tmp_result = _mm256_slli_epi16(tmp_result,1); tmp_result2 = _mm256_mulhi_epi16(a_i,a_i); tmp_result2 = _mm256_slli_epi16(tmp_result2,1); tmp_result2 = _mm256_mulhi_epi16(tmp_result2,scale_factor); tmp_result2 = _mm256_slli_epi16(tmp_result2,1); tmp_result2 = _mm256_mulhi_epi16(tmp_result2,int_ch_mag); tmp_result2 = _mm256_slli_epi16(tmp_result2,1); a_sq = _mm256_adds_epi16(tmp_result,tmp_result2);

// calculates a_sq = int_ch_mag*(a_r^2 + a_i^2)*scale_factor for 64-QAM
#define square_a_64qam_epi16(a_r,a_i,int_ch_mag,scale_factor,a_sq)  tmp_result = _mm256_mulhi_epi16(a_r,a_r); tmp_result = _mm256_slli_epi16(tmp_result,1); tmp_result = _mm256_mulhi_epi16(tmp_result,scale_factor); tmp_result = _mm256_slli_epi16(tmp_result,3); tmp_result = _mm256_mulhi_epi16(tmp_result,int_ch_mag); tmp_result = _mm256_slli_epi16(tmp_result,1); tmp_result2 = _mm256_mulhi_epi16(a_i,a_i); tmp_result2 = _mm256_slli_epi16(tmp_result2,1); tmp_result2 = _mm256_mulhi_epi16(tmp_result2,scale_factor); tmp_result2 = _mm256_slli_epi16(tmp_result2,3); tmp_result2 = _mm256_mulhi_epi16(tmp_result2,int_ch_mag); tmp_result2 = _mm256_slli_epi16(tmp_result2,1); a_sq = _mm256_adds_epi16(tmp_result,tmp_result2);

