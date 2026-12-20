/* Modificado para nextGeNBIot (2026-12): la codificación, la aleatorización y la colocación de los canales están
 * ahora en nb/phy/dl (nb_dl.h); aquí queda qué se manda en cada subtrama. */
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


#include "nb_ajustes.h" /* nextGeNBIot E4a: ajustes NB-IoT leidos una vez */
#include "PHY/LTE_TRANSPORT/defs_NB_IoT.h"
#include "PHY/LTE_TRANSPORT/proto_NB_IoT.h"
//#include "PHY/CODING/defs_NB_IoT.h"
//#include "PHY/LTE_REFSIG/defs_NB_IoT.h"
//#include "PHY/impl_defs_lte_NB_IoT.h"
//#include "PHY/impl_defs_top_NB_IoT.h"
#include "PHY/impl_defs_lte.h"
#include "nb_dl.h"
#include <stdlib.h>
#include <string.h>

static int nb_non_inband_mode(void)
{
  const int opmode = nb_ajustes()->opmode;
  return (opmode == 2 || opmode == 3) ? 1 : 0;
}

/////////////////////////////////////////////////////////////////////////////////////////

int generate_SIB1(NB_IoT_eNB_NDLSCH_t 		*sib1_struct,
                   nb_dl_prb_t              *prb,
                   LTE_DL_FRAME_PARMS 	    *frame_parms,
                   uint32_t 				frame,
                   uint32_t 				subframe,
                   uint8_t                  operation_mode,
                   uint8_t                release_v13_5_0)
{
 	int done=0;
 	uint8_t *sib1_pdu  = sib1_struct->harq_process->pdu;
 	uint8_t opr_mode = 3;
 	if(operation_mode>=2)
 	{
 		opr_mode =0;
 	}
	uint8_t tmp =0;
    uint8_t rep_val = 0;
    uint8_t start_frame = get_start_frame_SIB1_NB_IoT(frame_parms, get_rep_num_SIB1_NB_IoT(sib1_struct->repetition_number_SIB1));

    switch( get_rep_num_SIB1_NB_IoT(sib1_struct->repetition_number_SIB1) )
    {
      case 4:
              rep_val = 64;
      break;

      case 8:
              rep_val = 32;
      break;
              
      case 16:
              rep_val = 16;
      break;

      default:
            printf("Error in SIB1");

    }

    uint8_t var = 0;

    if(start_frame == 1)
    {
      var =1;
    }

    if(start_frame>=16)
    {
        tmp = 1;
    }

    uint8_t born_inf = 0 + start_frame*tmp;
    uint8_t born_sup = 16 + start_frame*tmp;

    if((subframe == 4)  && (frame%2 == var) && (born_inf<= frame % rep_val) && (frame % rep_val < born_sup ))
    {
        LOG_D(PHY,"[%3d][%2d] Generating SIB1\n",frame,subframe);
    	  int G = (operation_mode >= 2)
                  ? ((frame_parms->nb_antennas_tx_NB_IoT > 1) ? 304 : 320)
                  : get_G_SIB1_NB_IoT(frame_parms,operation_mode);

        if( frame % rep_val == var )
        {
            NB_IoT_DL_eNB_HARQ_t *h = sib1_struct->harq_process;
            nb_dl_codificar_npdsch(sib1_pdu, h->TBS / 8, h->e, 8 * G);   /* 8 subtramas */
            nb_dl_aleatorizar(h->e, h->s_e, 8 * G, nb_dl_cinit_npdsch(sib1_struct->rnti, frame, subframe, release_v13_5_0));
        }

        /* opr_mode: primer símbolo (0 standalone y banda de guarda, 3 in-band) */
        nb_dl_mapear(prb, &sib1_struct->harq_process->s_e[G * ((frame % 16) / 2)], opr_mode, 0, 12);
        done =1;
        frame_parms->flag_free_sf =1;
        
    }

 return(done);
}


//////////////////////////////////////////////////////////////////////////////
//////////////////////////////////////////////////////////////////////////////
/////////////////////////////////////////////////////////////////////////////
/////////////////////////////////////////////////////////////////////////////

int generate_SIB23(NB_IoT_eNB_NDLSCH_t 	  *SIB23,
	                 nb_dl_prb_t            *prb,
	                 LTE_DL_FRAME_PARMS 	  *frame_parms,
	                 uint32_t 			        frame,
	                 uint32_t 			        subframe,
                   uint8_t                release_v13_5_0)
{
    int done=0;

    if( SIB23->active == 1 )
    {
        //LOG_I(PHY,"[Frame: %d][Subframe: %d]sent SIB23\n",frame,subframe);

    	uint8_t *SIB23_pdu  = SIB23->harq_process->pdu;
	 	  uint32_t rep =  SIB23->resource_assignment;
	 	  const int non_ib = nb_non_inband_mode();
	 	  uint8_t eutra_control_region = non_ib ? 0 : 3;

	    uint32_t counter_rep    =  SIB23->counter_repetition_number;
	    uint32_t pointer_to_sf  =  SIB23->pointer_to_subframe;             /// to identify wich encoded subframe to transmit 

    	int G = non_ib ? ((frame_parms->nb_antennas_tx_NB_IoT > 1) ? 304 : 320) : get_G_NB_IoT(frame_parms);
    	uint8_t Nsf = SIB23->resource_assignment;   //value 2 or 8

        if(counter_rep == rep)
        {
            NB_IoT_DL_eNB_HARQ_t *h = SIB23->harq_process;
            nb_dl_codificar_npdsch(SIB23_pdu, h->TBS / 8, h->e, Nsf * G);
            nb_dl_aleatorizar(h->e, h->s_e, Nsf * G, nb_dl_cinit_npdsch(SIB23->rnti, frame, subframe, release_v13_5_0));
        }

        nb_dl_mapear(prb, &SIB23->harq_process->s_e[G * pointer_to_sf], eutra_control_region, 0, 12);

        SIB23->counter_repetition_number--;
        SIB23->pointer_to_subframe++;
        
        frame_parms->flag_free_sf =1;

        if(SIB23->counter_repetition_number == 0)
        {
        	SIB23->active = 0;
        	
        }
        done =1;
    }

 return(done);

}

////////////////////////////////////////////////////////////////////////


int generate_NDLSCH_NB_IoT(PHY_VARS_eNB           *eNB,
                           NB_IoT_eNB_NDLSCH_t 	  *RAR,
		                       nb_dl_prb_t            *prb,
		                       LTE_DL_FRAME_PARMS 	  *frame_parms,
		                       uint32_t 			        frame,
		                       uint32_t 			        subframe,
                           uint8_t                release_v13_5_0)
{  

    int done = 0;

    if( RAR->active == 1 )
    {
    	uint8_t *RAR_pdu  = RAR->harq_process->pdu;
      
      if(RAR->active_msg2 == 1 && RAR_pdu!=NULL)
      {
          int h = 0;
          while (h < 12 && (RAR_pdu[h] & 0x80)) h++;   /* subcabeceras con E=1 */
          uint8_t one_byte = RAR_pdu[h + 2]>>3;
          uint8_t subcarrier_spacing = one_byte & 0x01;
          eNB->ulsch_NB_IoT[0]->harq_process->subcarrier_spacing = subcarrier_spacing;
      }
      // make different between RAR data and NPDSCH data   // add a flag in NPDSCH to switch between RA and normal data transmission
	 	  uint32_t rep =  RAR->repetition_number;
	 	  const int non_ib = nb_non_inband_mode();
	 	  uint8_t  eutra_control_region = non_ib ? 0 : 3;

	    uint32_t counter_rep    =  RAR->counter_repetition_number;
	    uint32_t counter_sf_rep =  RAR->counter_current_sf_repetition;   /// for identifiying when to trigger new scrambling
	    uint32_t pointer_to_sf  =  RAR->pointer_to_subframe;             /// to identify wich encoded subframe to transmit 

    	int     G   = non_ib ? ((frame_parms->nb_antennas_tx_NB_IoT > 1) ? 304 : 320) : get_G_NB_IoT(frame_parms);
    	uint8_t Nsf = RAR->number_of_subframes_for_resource_assignment;

        //LOG_I(PHY,"[Frame: %d][Subframe: %d]sent RAR, rep : %d, counter_rep:%d, Num_res:%d\n",frame,subframe,rep,counter_rep,Nsf);

      if( (counter_rep == rep) && (counter_sf_rep == 0) && (pointer_to_sf == 0) )
      {

            nb_dl_codificar_npdsch(RAR_pdu, RAR->harq_process->TBS / 8, RAR->harq_process->e, Nsf * G);
      }

      /* Aleatorización nueva cada min(R, 4) repeticiones, con la trama y la subtrama de ese momento */
      if( (counter_sf_rep == 0) && (pointer_to_sf == 0) )
      {
            nb_dl_aleatorizar(RAR->harq_process->e, RAR->harq_process->s_e, Nsf * G,
                              nb_dl_cinit_npdsch(RAR->rnti, frame, subframe, 0));
      }


        if( rep > 4)
        {

		        RAR->counter_current_sf_repetition++;

		        nb_dl_mapear(prb, &RAR->harq_process->s_e[G * pointer_to_sf], eutra_control_region, 0, 12);

		        if(RAR->counter_current_sf_repetition == 4)
		        {
		        	RAR->pointer_to_subframe++;
		        	RAR->counter_current_sf_repetition =0;

		        	if (Nsf == RAR->pointer_to_subframe && (RAR->counter_repetition_number > 4))
		        	{
		        		RAR->counter_repetition_number = RAR->counter_repetition_number-4;
		        		RAR->pointer_to_subframe =0;
		        		RAR->counter_current_sf_repetition =0;

		        	} else {
                        
		        		RAR->active      = 0;
                RAR->active_msg2 = 0;
		        		done =1;
		        	}

		        }

        } else {

        		RAR->counter_current_sf_repetition++;

		        nb_dl_mapear(prb, &RAR->harq_process->s_e[G * pointer_to_sf], eutra_control_region, 0, 12);

		        if(RAR->counter_current_sf_repetition == rep)
		        {
		        	RAR->pointer_to_subframe++;
              RAR->counter_current_sf_repetition =0;

		        	if (Nsf == RAR->pointer_to_subframe)
		        	{
                       
		        		RAR->active      = 0;
                RAR->active_msg2 = 0;
		        		done =1;
		        	}

		        }
        }   
    }
	return(done);
}

/////////////////////////////////////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////////////////////////////
int generate_NPDCCH_NB_IoT(NB_IoT_eNB_NPDCCH_t 	  *DCI,
		                   nb_dl_prb_t            *prb,
		                   LTE_DL_FRAME_PARMS 	  *frame_parms,
		                   uint32_t 			  frame,
		                   uint32_t 			  subframe)
{
    int done=0;
    

 	for(int i=0; i<2; i++) 
    {		
    	/* Siempre agregación 2 (el PRB entero) y, como en OAI, los bits en npdcch_e[0] y la máscara de rnti[0] */

		    if( DCI->active[i] == 1)
		    {
                //LOG_I(PHY,"[Frame: %d][Subframe: %d]sent DCI\n",frame,subframe);
		    	uint8_t  *DCI_pdu  = DCI->pdu[i];
			 	uint32_t rep =  DCI->dci_repetitions[i];         /// repetition number
			 	const int non_ib = nb_non_inband_mode();
			 	uint8_t  eutra_control_region = non_ib ? 0 : 3;
			 	uint8_t num_bits_of_DCI =DCI->A[i];  //DCI->dci_bits_length;    /// value to be passed through nfapi when filling the PHY structures
			    uint32_t counter_rep    =  DCI->counter_repetition_number[i];          ////// Buffer for repetitions 

		    	int G = non_ib ? ((frame_parms->nb_antennas_tx_NB_IoT > 1) ? 304 : 320) : get_G_NB_IoT(frame_parms);
		    	////////////  uint8_t Nsf = DCI->number_of_subframes_for_resource_assignment;

		        if( counter_rep == rep )
		        {

		            nb_dl_codificar_dci(DCI_pdu, num_bits_of_DCI, DCI->rnti[0], DCI->npdcch_e[0], G);
		            nb_dl_aleatorizar(DCI->npdcch_e[0], DCI->npdcch_e[0], G, nb_dl_cinit_npdcch(subframe));
		        }

				/* Como en OAI: cada 4 repeticiones se aleatoriza otra vez encima de lo ya aleatorizado (docs/correcciones.md, O16) */
				if( ((counter_rep %4)== 0) && (counter_rep != rep) )
				{
					nb_dl_aleatorizar(DCI->npdcch_e[0], DCI->npdcch_e[0], G, nb_dl_cinit_npdcch(subframe));
				}

		        nb_dl_mapear(prb, DCI->npdcch_e[0], eutra_control_region, 0, 12);

				DCI->counter_repetition_number[i]--; 

		        if(DCI->counter_repetition_number[i] == 0)
		        { 	
                        //printf("DCI REP done\n");
		        		DCI->active[i] = 0;
		        		done =1;
		        }
		          
		    }
	}
	return(done);
}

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
