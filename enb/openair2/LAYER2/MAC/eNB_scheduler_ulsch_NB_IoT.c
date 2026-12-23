/* Modificado para nextGeNBIot (2026-12): O9, O24, O36, O37 y O38 (docs/correcciones.md). */
#include "nb_ajustes.h" /* nextGeNBIot E4a: ajustes NB-IoT leidos una vez */
#include <stdlib.h> /* getenv: patch16 */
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
 /*! \file eNB_scheduler_ulsch_NB_IoT.c
 * \brief handle UL UE-specific scheduling
 * \author  NTUST BMW Lab./Nick HO
 * \date 2017 - 2018
 * \email: nick133371@gmail.com
 * \version 1.0
 *
 */

#include "defs_NB_IoT.h"
#include "proto_NB_IoT.h"
#include "extern_NB_IoT.h"
#include "RRC/LITE/proto.h"
#include "RRC/LITE/extern.h"
#include "RRC/L2_INTERFACE/openair_rrc_L2_interface.h"

unsigned char str20[] = "DCI_uss";
unsigned char str21[] = "DATA_uss";

/* Narrowcast-NB: estado de la fase conectada (un solo modem, RNTI 0x0101) */
int nbiot_ul_ndi = 0;    /* NDI del ultimo bloque de subida recibido; tras un Msg3 vale 0 */
int nbiot_ul_wait = 0;   /* hay un turno de subida pendiente de recibir */
int nbiot_ul_end = 0;    /* ultima subtrama de ese turno */
int nbiot_ul_lost = 0;   /* turnos perdidos seguidos */
int nbiot_ul_last = 0;   /* ultima subida recibida o turno terminado */
int nbiot_dl_tries = 0;  /* reintentos de la bajada en curso */
/* nextGeNBIot O37: acceso aleatorio de un UE ya conectado */
int nbiot_cr = 0;          /* 1: falta la concesion del espacio comun que resuelve su contencion */
int nbiot_cr_desde = 0;    /* subtrama en que llego su Msg3 */
int nbiot_ul_dci_ndi = 0;  /* NDI de la ultima DCI N0 mandada a su C-RNTI */

// scheduling UL
#include "nb_mac.h"
#include "nb_ajustes.h"
int schedule_UL_NB_IoT(eNB_MAC_INST_NB_IoT *mac_inst,UE_TEMPLATE_NB_IoT *UE_info,uint32_t subframe, uint32_t frame, uint32_t H_SFN, UE_SCHED_CTRL_NB_IoT_t *UE_sched_ctrl_info){
	int i,ndi = 0,check_DCI_result = 0,check_UL_result = 0,candidate;
	uint32_t DL_end;
    //Scheduling resource temp buffer
    /* nextGeNBIot O9: estos temporales viven en la pila; antes se reservaban en cada intento y no se liberaban */
    sched_temp_DL_NB_IoT_t npdcch_tmp, *NPDCCH_info = &npdcch_tmp;
    sched_temp_UL_NB_IoT_t npusch_tmp, *NPUSCH_info = &npusch_tmp;
    memset(&npdcch_tmp, 0, sizeof npdcch_tmp);
    memset(&npusch_tmp, 0, sizeof npusch_tmp);
	  candidate = UE_info->R_max/UE_sched_ctrl_info->R_dci;
    uint32_t mcs = max_mcs[UE_info->multi_tone];
    uint32_t mappedMcsIndex=UE_info->PHR+(4 * UE_info->multi_tone);
    int TBS = 0;
    int Iru = 0, Nru, I_rep,N_rep,total_ru;
    int dly = 0,uplink_time = 0;
    static nb_mac_concesion_t ultima;
    nb_mac_concesion_t nueva = {0};

    if(UE_info->ul_total_buffer<=0)
    {
        LOG_D(MAC,"[%04d][ULSchedulerUSS][UE:%05d] No UL data in buffer\n", mac_inst->current_subframe, UE_info->rnti);
        return -1;
    }


    TBS=get_TBS_UL_NB_IoT(mcs,UE_info->multi_tone,Iru);
    LOG_I(MAC,"Initial TBS : %d UL_buffer: %d\n", TBS, UE_info->ul_total_buffer);

    // setting of the NDI
    /*
    if(UE_info->HARQ_round == 0)
    {
        ndi = 1-UE_info->oldNDI_UL;
        UE_info->oldNDI_UL=ndi;
    }
    */

    ndi = !nbiot_ul_ndi; /* Narrowcast-NB: alterna solo si el bloque anterior llego */

    for (i = 0; i < candidate; i++)
	  {
		    /*step 1 : Check DL resource is available for DCI N0 or not*/
		    check_DCI_result = check_resource_NPDCCH_NB_IoT(mac_inst,H_SFN, frame, subframe, NPDCCH_info, i, UE_sched_ctrl_info->R_dci);

        if( check_DCI_result != -1)
		    {
			     /*step 2 : Determine MCS / TBS / REP / RU number*/
            /*while((mapped_mcs[UE_info->CE_level][mappedMcsIndex]< mcs)||((TBS>UE_info->ul_total_buffer)&&(mcs>=0)))
                {
                    --mcs;
                    TBS=get_TBS_UL_NB_IoT(mcs,UE_info->multi_tone,Iru);
                }*/

            mcs = mapped_mcs[UE_info->CE_level][mappedMcsIndex];

            if (UE_info->ul_total_buffer == 10)
              mcs = 8;

            if (UE_info->ul_total_buffer == 31)
              mcs = 8;

            { /* Narrowcast-NB: el MCS mas robusto que quepa (minimo 3: 0 y 1 son BPSK, 2 comparte tabla con Msg3) */
                /* nextGeNBIot O24: se piden como mucho 125 bytes. Un UE Cat-NB1 no admite bloques de mas de 1000 bits
                   (TS 36.213 16.5.1.2) e ignora la concesion; lo que falte llega en el BSR y se concede despues. */
                const int pedido = UE_info->ul_total_buffer < 125 ? (int)UE_info->ul_total_buffer : 125;
                uint32_t m, tope = mcs < 3 ? 3 : mcs;
                for (m = 3; m < tope && get_TBS_UL_NB_IoT(m,UE_info->multi_tone,7) < pedido; m++) ;
                mcs = m; Iru = 0; TBS=get_TBS_UL_NB_IoT(mcs,UE_info->multi_tone,Iru);
                while((TBS<pedido)&&(Iru<7))
                    {
                        Iru++;
                        TBS=get_TBS_UL_NB_IoT(mcs,UE_info->multi_tone,Iru);
                    }
            }
            if (nb_ajustes()->ul_adaptativa) {
                /* un bloque perdido se repite con el mismo NDI y tiene que ser del mismo tamano */
                nueva = nbiot_ul_lost > 0 && ndi == nbiot_ul_dci_ndi && ultima.n_ru ? ultima : nb_mac_subida_concesion(UE_info->ul_total_buffer);
                mcs = nueva.mcs; Iru = nueva.i_ru; TBS = nueva.tbs;
            }


            LOG_D(MAC,"TBS : %d MCS %d I_RU %d\n", TBS, mcs, Iru);

            Nru = RU_table[Iru];
            DL_end = NPDCCH_info->sf_end;
            N_rep = get_N_REP(UE_info->CE_level);
            I_rep = get_I_REP(N_rep);
            total_ru = Nru * N_rep;

            LOG_D(MAC,"[%04d][ULSchedulerUSS][UE:%05d] Multi-tone:%d,MCS:%d,TBS:%d,UL_buffer:%d,DL_start:%d,DL_end:%d,N_rep:%d,N_ru:%d,Total_ru:%d,Iru:%d\n", mac_inst->current_subframe,UE_info->rnti,UE_info->multi_tone,mcs,TBS,UE_info->ul_total_buffer,NPDCCH_info->sf_start,DL_end,N_rep,Nru,total_ru,Iru);

            /*step 3 Check UL resource for Uplink data, we will loop the scheduling delay here */
            for(dly=0;dly<4;dly++)
            {
                uplink_time = DL_end +scheduling_delay[dly]+1;
                check_UL_result = nb_subida_fuera_nprach(uplink_time, total_ru, NPUSCH_info);
                if (check_UL_result == 1)
                  check_UL_result = Check_UL_resource(uplink_time,total_ru, NPUSCH_info, UE_info->multi_tone, 0);
                if (check_UL_result != -1)
                {

                //LOG_D(MAC,"[%04d][UL scheduler][UE:%05d] DCI content = scind : %d ResAssign : %d mcs : %d ndi : %d scheddly : %d RepNum : %d rv : %d DCIRep : %d\n", mac_inst->current_subframe,UE_info->rnti,DCI_N0->scind,DCI_N0->ResAssign,DCI_N0->mcs,DCI_N0->ndi,DCI_N0->Scheddly,DCI_N0->RepNum,DCI_N0->rv,DCI_N0->DCIRep);
                LOG_I(MAC,"[%04d][ULSchedulerUSS][%d][Success] complete scheduling with data size %d\n", mac_inst->current_subframe, UE_info->rnti, UE_info->ul_total_buffer);
                LOG_I(MAC,"[%04d][ULSchedulerUSS][%d] Multi-tone:%d,MCS:%d,TBS:%d,UL_buffer:%d,DL_start:%d,DL_end:%d,N_rep:%d,N_ru:%d,Total_ru:%d\n", mac_inst->current_subframe,UE_info->rnti,UE_info->multi_tone,mcs,TBS,UE_info->ul_total_buffer,NPDCCH_info->sf_start,DL_end,N_rep,Nru,total_ru);
                //LOG_D(MAC,"[%04d][ULSchedulerUSS][%d][Success] DCI content = scind : %d ResAssign : %d mcs : %d ndi : %d scheddly : %d RepNum : %d rv : %d DCIRep : %d\n", mac_inst->current_subframe, UE_info->rnti, DCI_N0->scind,DCI_N0->ResAssign,DCI_N0->mcs,DCI_N0->ndi,DCI_N0->Scheddly,DCI_N0->RepNum,DCI_N0->rv,DCI_N0->DCIRep);

                // step 5 resource allocation and generate scheduling result
                LOG_D(MAC,"[%04d][ULSchedulerUSS][UE:%05d] Generate result\n", mac_inst->current_subframe, UE_info->rnti);
                //generate_scheduling_result_UL(NPDCCH_info->sf_start, NPDCCH_info->sf_end,NPUSCH_info->sf_start, NPUSCH_info->sf_end,DCI_N0,UE_info->rnti, str20, str21);
                LOG_D(MAC,"[%04d][ULSchedulerUSS][UE:%05d] Maintain resource\n", mac_inst->current_subframe, UE_info->rnti);
                //fill_resource_DL();
                maintain_resource_DL(mac_inst,NPDCCH_info,NULL);

                adjust_UL_resource_list(NPUSCH_info);
                ultima = nueva;

                //Fill result to Output structure
                    UE_sched_ctrl_info->NPDCCH_sf_end=NPDCCH_info->sf_end;
                    UE_sched_ctrl_info->NPDCCH_sf_start=NPDCCH_info->sf_start;
                    UE_sched_ctrl_info->NPUSCH_sf_end=NPUSCH_info->sf_end;
                    UE_sched_ctrl_info->NPUSCH_sf_start=NPUSCH_info->sf_start;
                    UE_sched_ctrl_info->dci_n0_index_ndi=ndi;
                    UE_sched_ctrl_info->TBS=TBS;
                    UE_sched_ctrl_info->dci_n0_index_mcs=mcs;
                    UE_sched_ctrl_info->index_tbs=mcs;
                    UE_sched_ctrl_info->dci_n0_index_ru=Iru;
                    UE_sched_ctrl_info->dci_n0_n_ru=Nru;
                    UE_sched_ctrl_info->dci_n0_index_delay=dly;
                    UE_sched_ctrl_info->dci_n0_index_subcarrier=NPUSCH_info->subcarrier_indication;
                    UE_sched_ctrl_info->dci_n0_index_R_data=I_rep;

                    LOG_D(MAC,"[%04d][ULSchedulerUSS][%d][Success] Finish UL USS scheduling \n", mac_inst->current_subframe, UE_info->rnti);
                    return 0;
                }
            }

		}
        /*break now, we only loop one candidiate*/
        //break;
	}
  //----Daniel
  UE_sched_ctrl_info->flag_schedule_success=0;
  //----Daniel
  LOG_D(MAC,"[%04d][ULSchedulerUSS][%d][Fail] UL scheduling USS fail\n", mac_inst->current_subframe, UE_info->rnti);
	LOG_D(MAC,"[%04d][UL scheduler][UE:%05d] there is no available UL resource\n", mac_inst->current_subframe, UE_info->rnti);
	return -1;
}

/* nextGeNBIot O37: un UE conectado hace NPRACH cuando tiene datos y nadie le da turnos (TS 36.321 5.4.4). Su Msg3 lleva
   el C-RNTI y la contencion solo se resuelve con una concesion de subida nueva a ese C-RNTI (5.1.5) que, durante el
   acceso, espera en el espacio comun Type-2 (TS 36.213 tabla 16.5.1-4), no en el dedicado. */
static void nbiot_acceso_conectado(eNB_MAC_INST_NB_IoT *mac_inst, UE_TEMPLATE_NB_IoT *u)
{
  extern int Receive_From_RLC;
  if (u->direction == 3) { /* la bajada sin confirmar se repite despues, como reenvio (O38) */
    Receive_From_RLC = 1;
    if (!nbiot_dl_tries) nbiot_dl_tries = 1;
  }
  if (u->direction == 1 || u->direction == 3) waiting_flag_from_RLC = 1;
  u->direction = -1;
  nbiot_ul_ndi = nbiot_ul_dci_ndi; /* para el UE la concesion tiene que ser nueva: NDI alternado */
  nbiot_cr = 1; nbiot_cr_desde = mac_inst->current_subframe;
  nbiot_ra_libera_msg3(mac_inst, u->rnti);
  LOG_I(MAC, "acceso aleatorio del UE conectado %x: falta resolver la contencion\n", u->rnti);
}

/* La llama el planificador del espacio comun: k0 es la subtrama en que empieza. Usa el planificador de subida de siempre
   con R = Rmax/8 (DCIRep 0) y solo el primer candidato, como el RAR: el MAC no descuenta el SIB2/3 al colocar los demas
   (O21) y la DCI caeria donde el modem no mira. */
void nbiot_resolver_contencion(eNB_MAC_INST_NB_IoT *mac_inst, uint32_t k0)
{
  if (!nbiot_cr) return;
  UE_TEMPLATE_NB_IoT *u = get_ue_from_rnti(mac_inst, 0x0101);
  if (u == NULL || u->RRC_connected != 1) return;
  const int rmax = mac_inst->rrc_config.mac_NPRACH_ConfigSIB[0].mac_npdcch_NumRepetitions_RA_NB_IoT;
  UE_TEMPLATE_NB_IoT comun = *u;
  if (comun.ul_total_buffer <= 0) comun.ul_total_buffer = 60; /* sin BSR: como un turno por si acaso */
  UE_SCHED_CTRL_NB_IoT_t turno;
  memset(&turno, 0, sizeof turno);
  turno.R_dci = rmax >= 8 ? rmax / 8 : 1;
  comun.R_max = turno.R_dci; /* un solo candidato */
  uint32_t h, f, sf;
  convert_system_number(k0, &h, &f, &sf);
  if (schedule_UL_NB_IoT(mac_inst, &comun, sf, f, h, &turno) != 0) return; /* sin hueco: en el siguiente periodo */
  comun.R_max = rmax; /* para el DCIRep */

  DCIFormatN0_t *dci = (DCIFormatN0_t *)calloc(1, sizeof(DCIFormatN0_t));
  fill_DCI_N0(dci, &comun, &turno);
  generate_scheduling_result_UL(-1, -1, turno.NPUSCH_sf_start+3, turno.NPUSCH_sf_end+3, dci, u->rnti, (void *)0, (void *)0, 0, 0);
  schedule_result_t *r = (schedule_result_t *)calloc(1, sizeof(schedule_result_t));
  r->direction = UL;
  r->channel = NPDCCH;
  r->output_subframe = turno.NPDCCH_sf_start;
  r->end_subframe = turno.NPDCCH_sf_end;
  r->DCI_pdu = dci; /* lo libera el resultado de subida */
  r->rnti = u->rnti;
  r->desde_k0 = (turno.NPDCCH_sf_start + MAX_SUBFRAME - k0 % MAX_SUBFRAME) % MAX_SUBFRAME;
  r->rmax = rmax;
  insert_schedule_result(&schedule_result_list_DL, r->output_subframe, r);

  nbiot_ul_dci_ndi = dci->ndi;
  nbiot_ul_wait = 1; nbiot_ul_end = turno.NPUSCH_sf_end+3;
  nbiot_cr = 0;
  LOG_I(MAC, "contencion: DCI N0 en el espacio comun en %d, subida %d-%d, NDI %d\n", (int)turno.NPDCCH_sf_start,
        (int)turno.NPUSCH_sf_start+3, (int)turno.NPUSCH_sf_end+3, (int)dci->ndi);
}

void rx_sdu_NB_IoT(module_id_t module_id, int CC_id, frame_t frame, sub_frame_t subframe, uint16_t rnti, uint8_t *sdu, uint16_t  length)
{
    unsigned char  rx_ces[5], num_ce = 0, num_sdu = 0, *payload_ptr, i; // MAX Control element
    unsigned char  rx_lcids[5];//for NB_IoT-IoT, NB_IoT_RB_MAX should be fixed to 5 (2 DRB+ 3SRB) 
  unsigned short rx_lengths[5];
  //int UE_id = 0;
  int BSR_index=0;
  int DVI_index = 0;
  int PHR = 0;
  int ul_total_buffer = 0;
  //mac_NB_IoT_t *mac_inst;
  UE_TEMPLATE_NB_IoT *UE_info = NULL;
  uint8_t* msg4_rrc_pdu = NULL;
  LOG_D(MAC,"RX_SDU_IN\n");

  uint8_t first_6[6]; /* nextGeNBIot O9: receive_msg3_NB_IoT guarda una copia en la plantilla del acceso */


  // note: if lcid < 25 this is sdu, otherwise this is CE
  payload_ptr = parse_ulsch_header_NB_IoT(sdu, &num_ce, &num_sdu,rx_ces, rx_lcids, rx_lengths, length);

  LOG_D(MAC,"num_CE= %d, num_sdu= %d, rx_ces[0] = %d, rx_lcids =  %d, rx_lengths[0] = %d, length = %d\n",num_ce,num_sdu,rx_ces[0],rx_lcids[0],rx_lengths[0],length);

  { /* Narrowcast-NB: llego un bloque de subida */
    int m3 = !nbiot_ul_wait;
    for (i = 0; i < num_sdu; i++) if (rx_lcids[i] == CCCH_NB_IoT) { m3 = 1; nbiot_ul_dci_ndi = 0; } /* conexion nueva */
    for (i = 0; i < num_ce; i++)  if (rx_ces[i] == CRNTI) m3 = 1;
    nbiot_ul_ndi = m3 ? 0 : !nbiot_ul_ndi;
    nbiot_ul_wait = 0; nbiot_ul_lost = 0; nbiot_ul_last = mac_inst->current_subframe;
    UE_info = get_ue_from_rnti(mac_inst, rnti);
    if (UE_info != NULL) UE_info->ul_total_buffer = 0; /* lo actualiza el BSR, si viene */
    LOG_N(MAC,"SUBIDA recibida: %d bytes, %d SDU, %d CE, %s\n", length, num_sdu, num_ce, m3 ? "Msg3" : "datos");
  }

  for (i = 0; i < num_ce; i++)
  {
    switch(rx_ces[i])
    {
        case CRNTI: /* nextGeNBIot O37: solo si es el del UE conectado; si no, su acceso falla y empieza de nuevo */
          UE_info = get_ue_from_rnti(mac_inst, rnti);
          if (UE_info != NULL && UE_info->RRC_connected == 1 && (payload_ptr[0] << 8 | payload_ptr[1]) == rnti)
            nbiot_acceso_conectado(mac_inst, UE_info);
          payload_ptr+=2;
          break;
        case SHORT_BSR:
            // update BSR here
        LOG_I(MAC,"Update BSR, rnti : %d\n",rnti);
        UE_info = get_ue_from_rnti(mac_inst, rnti);
        BSR_index = payload_ptr[0] & 0x3f;
        if(UE_info != NULL)
        {          
          LOG_I(MAC,"Find UE in CE 2 list, update ul_total_buffer to %d bytes\n",BSR_table[BSR_index]);
          UE_info->ul_total_buffer = BSR_table[BSR_index];
        }
        else
          LOG_E(MAC,"UE info empty\n"); 
            payload_ptr+=1;
            break;
        default:
        LOG_D(MAC,"Received unknown MAC header (0x%02x)\n", rx_ces[i]);
        payload_ptr += rx_ces[i] == LONG_BSR ? 3 : (rx_ces[i] == POWER_HEADROOM || rx_ces[i] == TRUNCATED_BSR) ? 1 : 0; /* Narrowcast-NB */
                break;
        }
    }
    for (i = 0; i < num_sdu; i++)
    {
        switch(rx_lcids[i])
        {
            case CCCH_NB_IoT:
                
                // MSG3 content: |R|R|PHR|PHR|DVI|DVI|DVI|DVI|CCCH payload
                PHR = ((payload_ptr[0] >> 5) & 0x01)*2+((payload_ptr[0]>>4) & 0x01);
                DVI_index = (payload_ptr[0] >>3 & 0x01)*8+ (payload_ptr[0] >>2 & 0x01)*4 + (payload_ptr[0] >>1 & 0x01)*2 +(payload_ptr[0] >>0 & 0x01);
                ul_total_buffer = DV_table[DVI_index];
                LOG_D(MAC,"PHR = %d, ul_total_buffer = %d\n",PHR,ul_total_buffer);
                // go to payload
                if (rx_lengths[i] < 2) break; /* O36: el informe DV/PHR y al menos un byte de CCCH */
                payload_ptr+=1; 
		            // Note that the first 6 byte (48 bits) of this CCCH SDU should be encoded in the MSG4 for contention resolution 
                /*printf("CCCH SDU content: ");
                  for(int a = 0; a<9;a++)
                    printf("%02x ",payload_ptr[a]);
                  printf("\n");*/
                rx_lengths[i]-=1;
                for (int a = 0; a < 6; a++) first_6[a] = a < rx_lengths[i] ? payload_ptr[a] : 0; /* O36: inicio del CCCH */
                mac_rrc_data_ind(
                  module_id,
                  CC_id,
                  frame,subframe,
                  rnti,
                  CCCH,
                  (uint8_t*)payload_ptr,
                  rx_lengths[i],
                  1,
                  module_id,
                  0);
                LOG_D(MAC,"rx_lengths : %d\n", rx_lengths[i]);
                msg4_rrc_pdu = mac_rrc_msg3_ind_NB_IoT(payload_ptr,rnti,rx_lengths[i]);
                if (Valid_msg3 == 1)
                {
                  receive_msg3_NB_IoT(mac_inst,rnti,PHR,ul_total_buffer,first_6,msg4_rrc_pdu);
                }else
                {
                  LOG_E(MAC,"Not available RA here\n");
                  Valid_msg3 = 1;
                }
                LOG_D(MAC,"Contention resolution ID = %02x %02x %02x %02x %02x %02x\n",first_6[0],first_6[1],first_6[2],first_6[3],first_6[4],first_6[5]);
          break;
            case DCCH0_NB_IoT:
            case DCCH1_NB_IoT:
                if (rx_lengths[i] < 2) break; /* O36: menor que una cabecera RLC AM */
                LOG_I(MAC,"DCCH PDU Here\n");
                {
                  block_RLC = 0;
                  LOG_D(MAC,"Length: %d\n",rx_lengths[i]);
                  /*
                    for (x=0;x<rx_lengths[i];x++)
                      printf("%02x ",payload_ptr[x]);
                    printf("\n");
                  */
                  mac_rlc_data_ind(
                    module_id,
                    rnti,
                    module_id,
                    frame,
                    1,
                    0,
                    rx_lcids[i],
                    //1,/* change channel_id equals 1 (SRB) */
                    (char *)payload_ptr,
                    rx_lengths[i],
                    1,
                    NULL);//(unsigned int*)crc_status);
                      // trigger DL scheduler
                  RLC_RECEIVE_MSG5_FAILED = 0; /* Narrowcast-NB: un repetido se descarta, no se reinterpreta */
                  if (UE_info != NULL)
                  {
                    //UE_info->direction = 1; //1 for DL scheduler
                    LOG_D(MAC,"After receive Msg5, change the UE scheduling direction to DL\n");
                  }
                }

          break;
            // all the DRBS
            case DTCH0_NB_IoT:
            default:
                //NB_IoT_mac_rlc_data_ind(payload_ptr,mac_inst,rnti);
          break;
        }
        payload_ptr+=rx_lengths[i];
    }

   
}

/* Lee la cabecera MAC de un bloque de subida (TS 36.321 6.1.2). nextGeNBIot O36: la cabecera llega por radio, asi que no
   se lee nada fuera del bloque, no se anotan mas de NB_MAX_SUBPDU subcabeceras de cada clase (el tamano de los arrays de
   rx_sdu_NB_IoT) y la suma de cabecera y contenidos tiene que caber. Si algo no cuadra, el bloque no lleva nada. */
#define NB_MAX_SUBPDU 5
uint8_t *parse_ulsch_header_NB_IoT( uint8_t *mac_header,
                             uint8_t *num_ce,
                             uint8_t *num_sdu,
                             uint8_t *rx_ces,
                             uint8_t *rx_lcids,
                             uint16_t *rx_lengths,
                             uint16_t tb_length ){

  int not_done = 1, num_ces = 0, num_sdus = 0, leidos = 0, contenido = 0;

  *num_ce = 0;
  *num_sdu = 0;

  while (not_done) {
    if (leidos >= tb_length) goto malo;
    const SCH_SUBHEADER_FIXED_NB_IoT *fija = (const SCH_SUBHEADER_FIXED_NB_IoT *)(mac_header + leidos);
    const int lcid = fija->LCID;
    if (fija->E == 0) not_done = 0;

    if (lcid < EXTENDED_POWER_HEADROOM) { /* SDU */
      int length;
      if (num_sdus >= NB_MAX_SUBPDU) goto malo;
      if (!not_done) { /* la ultima SDU ocupa lo que queda */
        leidos++;
        length = tb_length - leidos - contenido;
      } else {
        if (leidos + 2 > tb_length) goto malo;
        if (((const SCH_SUBHEADER_SHORT_NB_IoT *)(mac_header + leidos))->F == 0) {
          length = ((const SCH_SUBHEADER_SHORT_NB_IoT *)(mac_header + leidos))->L;
          leidos += 2;
        } else {
          if (leidos + 3 > tb_length) goto malo;
          const SCH_SUBHEADER_LONG_NB_IoT *larga = (const SCH_SUBHEADER_LONG_NB_IoT *)(mac_header + leidos);
          length = ((larga->L_MSB & 0x7f) << 8) | (larga->L_LSB & 0xff);
          leidos += 3;
        }
      }
      if (length < 0) goto malo;
      rx_lcids[num_sdus] = lcid;
      rx_lengths[num_sdus] = length;
      num_sdus++;
      contenido += length;
    } else { /* elemento de control (PHR, BSR, C-RNTI) o relleno */
      leidos++;
      if (lcid != SHORT_PADDING) {
        if (num_ces >= NB_MAX_SUBPDU) goto malo;
        rx_ces[num_ces++] = lcid;
        if (lcid == LONG_BSR) contenido += 3;
        else if (lcid == CRNTI) contenido += 2;
        else if (lcid == POWER_HEADROOM || lcid == TRUNCATED_BSR || lcid == SHORT_BSR) contenido += 1;
      }
    }
    if (leidos + contenido > tb_length) goto malo;
  }

  *num_ce = num_ces;
  *num_sdu = num_sdus;
  return mac_header + leidos;

malo:
  LOG_W(MAC, "cabecera MAC de subida incoherente (%d bytes): se ignora el bloque\n", (int)tb_length);
  return mac_header;
}

void fill_DCI_N0(DCIFormatN0_t *DCI_N0, UE_TEMPLATE_NB_IoT *UE_info, UE_SCHED_CTRL_NB_IoT_t *UE_sched_ctrl_info)
{
    DCI_N0->type = 0;
    DCI_N0->scind = UE_sched_ctrl_info->dci_n0_index_subcarrier;
    DCI_N0->ResAssign = UE_sched_ctrl_info->dci_n0_index_ru;
    DCI_N0->mcs = UE_sched_ctrl_info->dci_n0_index_mcs;
    DCI_N0->ndi = UE_sched_ctrl_info->dci_n0_index_ndi;
    DCI_N0->Scheddly = UE_sched_ctrl_info->dci_n0_index_delay;
    DCI_N0->RepNum = UE_sched_ctrl_info->dci_n0_index_R_data;
    DCI_N0->rv = 0; // rv will loop 0 & 2
    DCI_N0->DCIRep = get_DCI_REP(UE_sched_ctrl_info->R_dci,UE_info->R_max);
    //DCI_N0->DCIRep = UE_sched_ctrl_info->dci_n0_index_R_dci;
    LOG_D(MAC,"[fill_DCI_N0] Type %d scind %d I_ru %d I_mcs %d ndi %d I_delay %d I_rep %d RV %d I_dci %d\n", DCI_N0->type, DCI_N0->scind, DCI_N0->ResAssign, DCI_N0->mcs, DCI_N0->ndi, DCI_N0->Scheddly, DCI_N0->RepNum, DCI_N0->rv, DCI_N0->DCIRep);
}
