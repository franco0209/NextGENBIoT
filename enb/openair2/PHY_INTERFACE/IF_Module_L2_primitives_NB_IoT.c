/* Modificado para nextGeNBIot (2026-12): O23, O27-O29 y O37 (docs/correcciones.md). */
#include "nb_mac.h"
#include "nb_ajustes.h" /* nextGeNBIot E4a: ajustes NB-IoT leidos una vez */
#include <stdlib.h> /* getenv: patch16 */
#include "IF_Module_L2_primitives_NB_IoT.h"
#include "LAYER2/MAC/proto_NB_IoT.h"
#include "LAYER2/MAC/extern_NB_IoT.h"

int tmp = 0;
//int block_rach = 0;
int first_msg4 = 0;
int rach_count = 0;

void simulate_preamble(UL_IND_NB_IoT_t *UL_INFO, int CE, int sc)
{
      UL_INFO->nrach_ind.number_of_initial_scs_detected = 1;
      UL_INFO->nrach_ind.nrach_pdu_list[0].nrach_indication_rel13.initial_sc       = sc;
      UL_INFO->nrach_ind.nrach_pdu_list[0].nrach_indication_rel13.timing_advance   = 0;
      UL_INFO->nrach_ind.nrach_pdu_list[0].nrach_indication_rel13.nrach_ce_level   = CE;
}

void enable_preamble_simulation(UL_IND_NB_IoT_t *UL_INFO,int i)
{
  if(i == 1)
  {
    // simulate preamble session
    /*
    if(UL_INFO->frame==60 && UL_INFO->subframe==2 && (tmp%3==0))
    {
      simulate_preamble(UL_INFO,0,2);
      tmp++;
    }
    if(UL_INFO->frame==100 && UL_INFO->subframe==2 && (tmp%3==1))
    {
      simulate_preamble(UL_INFO,1,13);
      tmp++;
    }
    */
    if(UL_INFO->frame==516 && UL_INFO->subframe==8)
    {
      simulate_preamble(UL_INFO,2,26);
      //tmp++;
    }
  }
}

void simulate_msg3(UL_IND_NB_IoT_t *UL_INFO)
{
	uint8_t *msg3 = NULL;
	msg3 = (uint8_t *) malloc (11*sizeof(uint8_t));
  msg3[0] = 0;
  msg3[1] = 58;
  msg3[2] = 42; // 2A
  msg3[3] = 179; // B3
  msg3[4] = 84; // 54
  msg3[5] = 141; // 8D
  msg3[6] = 43; // 2B
  msg3[7] = 52; // 34
  msg3[8] = 64; // 40
  msg3[9] = 0;
  msg3[10] = 0;
	UL_INFO->RX_NPUSCH.number_of_pdus = 1;
	UL_INFO->module_id = 0;
	UL_INFO->CC_id = 0;
	UL_INFO->frame = 521;
	UL_INFO->subframe = 1;
	UL_INFO->RX_NPUSCH.rx_pdu_list = (nfapi_rx_indication_pdu_t * )malloc(sizeof(nfapi_rx_indication_pdu_t));
	UL_INFO->RX_NPUSCH.rx_pdu_list->rx_ue_information.rnti = 0x0101;
	UL_INFO->RX_NPUSCH.rx_pdu_list->data = msg3;
	UL_INFO->RX_NPUSCH.rx_pdu_list->rx_indication_rel8.length = 11; 
}
void enable_msg3_simulation(UL_IND_NB_IoT_t *UL_INFO, int i)
{
  if(i==1)
  {
	if(UL_INFO->frame==521 && UL_INFO->subframe==1)
	{
		simulate_msg3(UL_INFO);
	}
  }
}
extern int nbiot_ul_ndi, nbiot_ul_wait, nbiot_ul_end, nbiot_ul_lost, nbiot_ul_last, nbiot_dl_tries;
extern int nbiot_cr, nbiot_cr_desde; /* O37 */
static int nbiot_ra_until = 0; /* no dar turnos mientras hay un acceso aleatorio en curso */
/* nextGeNBIot O29: liberación de la conexión. El RRC encola RRCConnectionRelease-NB en SRB1bis y avisa; cuando el módem
   confirma el bloque (HARQ ACK) y no queda nada por mandar, se le deja una subida para el estado RLC y la conexión se da
   por terminada. Si pasan 2 s sin que confirme ningún bloque, también. 0: nada; 1: pedida por el RRC; 2: entregándose;
   3: entregada. */
static int nbiot_liberacion = 0;
static int nbiot_liberacion_desde = 0;
void nbiot_mac_liberar(void) { __atomic_store_n(&nbiot_liberacion, 1, __ATOMIC_RELEASE); }
static void nbiot_fin_conexion(UE_TEMPLATE_NB_IoT *u, const char *motivo)
{
  LOG_I(MAC, "conexion liberada (%s)\n", motivo);
  u->RRC_connected = 0; u->direction = -1; u->ul_total_buffer = 0;
  nbiot_ul_wait = 0;
  __atomic_store_n(&nbiot_liberacion, 0, __ATOMIC_RELEASE);
}
/* Narrowcast-NB: decide que toca (bajada, subida o esperar) para el unico modem conectado. Se llama en cada subtrama. */
static void nbiot_supervisor(int now, int frame, int subframe)
{
  UE_TEMPLATE_NB_IoT *u = get_ue_from_rnti(mac_inst, 0x0101);
  mac_rlc_status_resp_t st;
  static int polls = 0;
  static int estado_desde = -1; /* O27: desde cuándo espera un estado RLC sin datos que lo acompañen */
  if (u == NULL || u->RRC_connected != 1) {
    extern int Receive_From_RLC; /* O28: un bloque de bajada sin colocar de la conexión anterior no pasa a la siguiente */
    polls = 0; waiting_flag_from_RLC = 0; estado_desde = -1; Receive_From_RLC = 0; nbiot_dl_tries = 0;
    __atomic_store_n(&nbiot_liberacion, 0, __ATOMIC_RELEASE);
    nbiot_cr = 0;
    return;
  }
  {
    const int fase = __atomic_load_n(&nbiot_liberacion, __ATOMIC_ACQUIRE);
    if (fase == 1) { __atomic_store_n(&nbiot_liberacion, 2, __ATOMIC_RELEASE); nbiot_liberacion_desde = now; }
    else if (fase && (now - nbiot_liberacion_desde + MAX_SUBFRAME) % MAX_SUBFRAME > 2000) {
      nbiot_fin_conexion(u, "el modem lleva 2 s sin confirmar nada");
      return;
    }
  }
  if (nbiot_cr) { /* O37: hasta que salga la concesión del espacio común, nada en el dedicado: el módem no lo mira */
    if ((now - nbiot_cr_desde + MAX_SUBFRAME) % MAX_SUBFRAME > 1024) nbiot_cr = 0; /* su temporizador (pp4) ya venció */
    return;
  }
  if (nbiot_ul_wait) {
    if (now < nbiot_ul_end + 12) return;
    nbiot_ul_wait = 0; nbiot_ul_last = now; /* no llego: mismo NDI y mismo tamano, el modem lo repite */
    if (nbiot_liberacion == 3) { nbiot_fin_conexion(u, "entregada; no llega su estado RLC"); return; }
    if (u->direction == -1 && ++nbiot_ul_lost <= 12) {
      LOG_N(MAC,"SUBIDA perdida, se repite el turno (%d)\n", nbiot_ul_lost);
      if (u->ul_total_buffer <= 0) u->ul_total_buffer = 60;
      u->direction = 0;
    }
    return;
  }
  if (u->direction != -1) return; /* ya hay algo en marcha */
  if (now < nbiot_ra_until) return;
  if (waiting_flag_from_RLC != 1 && (now & 7)) return;
  st = mac_rlc_status_ind(0, 0x0101, 0, frame, subframe, 1, 0, DCCH0_NB_IoT, 0);
  if (waiting_flag_from_RLC == 1 || st.bytes_in_buffer > 4) { /* hay datos (mas que un STATUS suelto) */
    waiting_flag_from_RLC = 0; polls = 0; estado_desde = -1; u->direction = 1; return;
  }
  /* nextGeNBIot O27: un estado RLC suelto también se manda. Antes solo salía acompañando a datos y, si no los había, el
     módem repetía su última subida hasta el máximo de retransmisiones. Se esperan 64 subtramas por si llegan datos y
     van juntos; no mucho más, porque el módem lo reclama a los 250 ms (t-PollRetransmit del RRCConnectionSetup-NB). */
  if (st.bytes_in_buffer <= 0) estado_desde = -1;
  else if (estado_desde < 0) estado_desde = now;
  else if ((now - estado_desde + MAX_SUBFRAME) % MAX_SUBFRAME >= 64) { estado_desde = -1; u->direction = 1; return; }
  if (u->ul_total_buffer > 0) { u->direction = 0; polls = 0; return; } /* el modem dijo que tiene datos */
  if (nbiot_ul_lost <= 12 && polls < 200 && (nbiot_ul_last < 0 || now > nbiot_ul_last + 40)) { /* turno por si acaso */
    polls++; nbiot_ul_last = now; u->ul_total_buffer = 60; u->direction = 0;
  }
}

/* nextGeNBIot O23: subtrama para la que se programa (4 por delante de la recibida), siempre menor que MAX_SUBFRAME. Cuando el
 * H-SFN da la vuelta, baja a la vez todo lo que el MAC guarda en subtramas absolutas. */
static uint32_t nb_mac_ahora(const UL_IND_NB_IoT_t *u)
{
  static int64_t anterior = -1;
  const uint32_t ahora = (u->hypersfn*10240 + u->frame*10 + u->subframe + 4) % MAX_SUBFRAME;
  if (anterior < 0) {
    if (nb_ajustes()->hsfn_inicial) nb_mac_desplazar(mac_inst, nb_ajustes()->hsfn_inicial*10240); /* solo pruebas */
  } else if (anterior - ahora > MAX_SUBFRAME/2) {
    nb_mac_desplazar(mac_inst, -MAX_SUBFRAME);
    nbiot_ul_end -= MAX_SUBFRAME;
    nbiot_ra_until -= MAX_SUBFRAME;
    if (nbiot_ul_last >= 0) nbiot_ul_last -= MAX_SUBFRAME;
    LOG_I(MAC, "vuelta de la hipertrama: el tiempo del MAC pasa de %d a %u\n", (int)anterior, ahora);
  }
  anterior = ahora;
  return ahora;
}

// Sched_INFO as a input for the scheduler
void UL_indication_NB_IoT(UL_IND_NB_IoT_t *UL_INFO)
{
    int i=0;
    const uint32_t abs_subframe = nb_mac_ahora(UL_INFO);
    UE_TEMPLATE_NB_IoT *ue_info = (UE_TEMPLATE_NB_IoT *)0;
    uint16_t tmp_rnti;


    enable_preamble_simulation(UL_INFO,0);

    enable_msg3_simulation(UL_INFO,0);

    //If there is a preamble, do the initiate RA procedure
    if(UL_INFO->nrach_ind.number_of_initial_scs_detected>0)
    {
      // only use one preamble now
      //for(i=0;i<UL_INFO->nrach_ind.number_of_initial_scs_detected;i++)
      for(i=0;i<1;i++)
      {
        if(UE_state_machine == initial_access )
        {
          // initiate_ra here, some useful inforamtion : 
          nb_mac_subida_olvidar();
          nbiot_ra_until = abs_subframe + 596; /* Narrowcast-NB */
          LOG_D(MAC,"Init_RA_NB_IoT in, index of sc = %d\n",(UL_INFO->nrach_ind.nrach_pdu_list+i)->nrach_indication_rel13.initial_sc);
          init_RA_NB_IoT(mac_inst,
                      (UL_INFO->nrach_ind.nrach_pdu_list+i)->nrach_indication_rel13.initial_sc,
                      (UL_INFO->nrach_ind.nrach_pdu_list+i)->nrach_indication_rel13.nrach_ce_level,
                      UL_INFO->frame,
                      //timing_offset = Timing_advance * 16
                      (UL_INFO->nrach_ind.nrach_pdu_list+i)->nrach_indication_rel13.timing_advance*16
                      );
        }else if (UE_state_machine == rach_for_auth_rsp)
        {
          LOG_N(MAC,"It is the second time that this UE try to rach\n");
                    init_RA_NB_IoT(mac_inst,
                      (UL_INFO->nrach_ind.nrach_pdu_list+i)->nrach_indication_rel13.initial_sc,
                      (UL_INFO->nrach_ind.nrach_pdu_list+i)->nrach_indication_rel13.nrach_ce_level,
                      UL_INFO->frame,
                      //timing_offset = Timing_advance * 16
                      (UL_INFO->nrach_ind.nrach_pdu_list+i)->nrach_indication_rel13.timing_advance*16
                      );
          //block_rach = 2;

        }else if (UE_state_machine == rach_for_next || UE_state_machine == rach_for_TAU)
        {
          //rach_count++;
          //if (rach_count%3==0)
          //{
          LOG_N(MAC,"It is the third time that this UE try to rach\n");
                    init_RA_NB_IoT(mac_inst,
                      (UL_INFO->nrach_ind.nrach_pdu_list+i)->nrach_indication_rel13.initial_sc,
                      (UL_INFO->nrach_ind.nrach_pdu_list+i)->nrach_indication_rel13.nrach_ce_level,
                      UL_INFO->frame,
                      //timing_offset = Timing_advance * 16
                      (UL_INFO->nrach_ind.nrach_pdu_list+i)->nrach_indication_rel13.timing_advance*16
                      );

          UE_state_machine = rach_for_TAU;
          //}
        }
      }
    }
    
    UL_INFO->nrach_ind.number_of_initial_scs_detected = 0;

    /* Disable crc function for now
    // crc indication if there is error for this round UL transmission
    if(UL_INFO->crc_ind.number_of_crcs>0)
    {
      for(i=0;i<UL_INFO->crc_ind.number_of_crcs;i++)
      {
        if((UL_INFO->crc_ind.crc_pdu_list+i)->crc_indication_rel8.crc_flag == 0)
        {
          //unsuccessfully received this UE PDU
          //UE_info = get_ue_from_rnti(mac_inst,((UL_INFO->crc_ind.crc_pdu_list)+i)->rx_ue_information.rnti);
          //UE_info->HARQ_round++;
        }
      }
    }
	 */
    // Check if there is any feed back of HARQ
    if(UL_INFO->nb_harq_ind.nb_harq_indication_body.number_of_harqs>0)
    {
      //LOG_I(MAC,"Recieved Ack of DL Data, rnti : %x\n",UL_INFO->nb_harq_ind.nb_harq_indication_body.nb_harq_pdu_list[0].rx_ue_information.rnti);
      ue_info = get_ue_from_rnti(mac_inst,UL_INFO->nb_harq_ind.nb_harq_indication_body.nb_harq_pdu_list[0].rx_ue_information.rnti);
      if (ue_info == NULL) {
        LOG_E(MAC,"HARQ DL de un RNTI desconocido: se ignora\n");
      } else if (ue_info->direction==3)
      {
        if(UL_INFO->nb_harq_ind.nb_harq_indication_body.nb_harq_pdu_list[0].nb_harq_indication_fdd_rel13.harq_tb1==1)
        {  
          LOG_I(MAC,"This UE get the response of HARQ DL : ACK\n");
          nbiot_dl_tries = 0; ue_info->direction = -1; nbiot_ul_last = -1; /* decide nbiot_supervisor() */
          if (nbiot_liberacion == 2) {
            nbiot_liberacion_desde = (int)abs_subframe; /* el plazo cuenta desde el último bloque confirmado */
            if (mac_rlc_status_ind(0, 0x0101, 0, UL_INFO->frame, UL_INFO->subframe, 1, 0, DCCH0_NB_IoT, 0).bytes_in_buffer == 0)
              nbiot_liberacion = 3;
          }
        }else
        {
          extern int Receive_From_RLC;
          LOG_N(MAC,"Datos de bajada: NACK, intento %d\n", nbiot_dl_tries+1);
          /* reenvia la MAC PDU guardada; O37: la decide el supervisor, que no da turnos durante un acceso aleatorio */
          if (++nbiot_dl_tries <= 6) { Receive_From_RLC = 1; waiting_flag_from_RLC = 1; ue_info->direction = -1; }
          else { nbiot_dl_tries = 0; ue_info->direction = -1; }
        }
      }
      else
      { 
        {
          const uint16_t rn = UL_INFO->nb_harq_ind.nb_harq_indication_body.nb_harq_pdu_list[0].rx_ue_information.rnti;
          if (UL_INFO->nb_harq_ind.nb_harq_indication_body.nb_harq_pdu_list[0].nb_harq_indication_fdd_rel13.harq_tb1==1 || nb_ajustes()->fake_msg3) {
            LOG_I(MAC,"MSG4 ACK: UE %x conectado\n", rn);
            receive_msg4_ack_NB_IoT(mac_inst, rn);
          } else {
            LOG_I(MAC,"MSG4 NACK: UE %x, se retransmite\n", rn);
            msg4_do_retransmit_NB_IoT(mac_inst, rn);
          }
        }
      }
    }

    UL_INFO->nb_harq_ind.nb_harq_indication_body.number_of_harqs = 0;
    //If there is a Uplink SDU which needs to send to MAC

    if(UL_INFO->RX_NPUSCH.number_of_pdus>0)
    {
      for(i=0;i<UL_INFO->RX_NPUSCH.number_of_pdus;i++)
      {
        nbiot_ra_until = 0; /* Narrowcast-NB */
        printf("The Receive MAC PDU:");
        int x = 0;
        for (x = 0; x < (UL_INFO->RX_NPUSCH.rx_pdu_list+i)->rx_indication_rel8.length; x ++)
        {
          printf("%02x ", (UL_INFO->RX_NPUSCH.rx_pdu_list+i)->data[x]);
        }

        printf("\n");
        //For MSG3, Normal Uplink Data, NAK
        rx_sdu_NB_IoT(UL_INFO->module_id,
                      UL_INFO->CC_id,
                      UL_INFO->frame,
                      UL_INFO->subframe,
                      (UL_INFO->RX_NPUSCH.rx_pdu_list+i)->rx_ue_information.rnti,
                      (UL_INFO->RX_NPUSCH.rx_pdu_list+i)->data,
                      (UL_INFO->RX_NPUSCH.rx_pdu_list+i)->rx_indication_rel8.length
                      );
        if (nbiot_liberacion == 3) { /* O29: ya ha tenido su subida */
          UE_TEMPLATE_NB_IoT *u = get_ue_from_rnti(mac_inst, 0x0101);
          if (u != NULL) nbiot_fin_conexion(u, "confirmada por el modem");
        }

      }
    }

	  UL_INFO->RX_NPUSCH.number_of_pdus = 0;

    if(UL_INFO->hypersfn==1 && UL_INFO->frame==0)
    {
      LOG_D(MAC,"IF L2 hypersfn:%d frame: %d ,subframe: %d \n",UL_INFO->hypersfn,UL_INFO->frame,UL_INFO->subframe);
    }
    
    nbiot_supervisor(abs_subframe, UL_INFO->frame, UL_INFO->subframe);
    //abs_subframe = UL_INFO->frame*10+UL_INFO->subframe +4;

    //LOG_I(MAC,"Enter scheduler in subframe %d\n",abs_subframe);
    //scheduler here
    //Schedule subframe should be next four subframe, means that UL_INFO->frame*10+UL_INFO->subframe + 4
    
    eNB_dlsch_ulsch_scheduler_NB_IoT(mac_inst,abs_subframe);
    mac_inst->if_inst_NB_IoT->schedule_response(&mac_inst->Sched_INFO);

    LOG_D(MAC,"After scheduler & schedule response\n");

    /*
    free(SCHED_info->TX_req->tx_request_body.tx_pdu_list);
    free(SCHED_info->HI_DCI0_req->hi_dci0_request_body.hi_dci0_pdu_list);
    free(SCHED_info->DL_req->dl_config_request_body.dl_config_pdu_list);
    free(SCHED_info->UL_req->ul_config_request_body.ul_config_pdu_list);
    
    free(SCHED_info->TX_req);
    free(SCHED_info->HI_DCI0_req);
    free(SCHED_info->DL_req);
    free(SCHED_info->UL_req);
    */
}
