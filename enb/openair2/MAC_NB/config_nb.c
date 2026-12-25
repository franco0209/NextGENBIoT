/* nextGeNBIot: configura el MAC y la radio con la información de sistema del RRC. */
#include "nb_mac.h"
#include "nb_radio.h"
#include "nb_ajustes.h"
#include "nb_config.h"
#include "mac_nb.h"
#include "UTIL/LOG/log.h"
#include "assertions.h"

static int min_int(int a, int b) { return a < b ? a : b; }

/* El RRC ya tiene la información de sistema: arrancan la capa física y el planificador */
void mac_nb_configurar(const nb_si_t *si)
{
  static const int periodo[8] = {40, 80, 160, 240, 320, 640, 1280, 2560}, desplaza[7] = {0, 12, 24, 36, 2, 18, 34};
  static const int ventana[8] = {2, 3, 4, 5, 6, 7, 8, 10}, contencion[8] = {1, 2, 3, 4, 8, 16, 32, 64};   /* periodos del NPDCCH */
  static const double g[8] = {1.5, 2, 4, 8, 16, 32, 48, 64};
  const RadioResourceConfigCommonSIB_NB_r13_t *r = &si->sib2->radioResourceConfigCommon_r13;
  const int niveles = r->nprach_Config_r13.nprach_ParametersList_r13.list.count, sib1 = si->mib.message.schedulingInfoSIB1_r13;
  const int celda = si->conf.Nid_cell[0], en_nprach = nb_ajustes()->ul_en_nprach;

  AssertFatal(niveles > 0, "el SIB2 no trae configuracion del NPRACH\n");
  AssertFatal(sib1 >= 0 && sib1 <= 11, "schedulingInfoSIB1 %d no existe\n", sib1);

  const NPRACH_Parameters_NB_r13_t *n = r->nprach_Config_r13.nprach_ParametersList_r13.list.array[0];
  const int nprach_periodo = periodo[n->nprach_Periodicity_r13], nprach_inicio = 8 << n->nprach_StartTime_r13;
  nb_radio_acceso(nprach_periodo, nprach_inicio, desplaza[n->nprach_SubcarrierOffset_r13], 12 * (n->nprach_NumSubcarriers_r13 + 1),
                  1 << n->npdcch_NumRepetitions_RA_r13, sib1);

  const RACH_Info_NB_r13_t *rach = r->rach_ConfigCommon_r13.rach_InfoList_r13.list.array[0];
  const int periodo_css = (1 << n->npdcch_NumRepetitions_RA_r13) * g[n->npdcch_StartSF_CSS_RA_r13];
  const int repite = 4 << sib1 % 3;        /* TS 36.213, tablas 16.4.1.3-3 y -4 */
  const PCCH_Config_NB_r13_t *pcch = &r->pcch_Config_r13;
  AssertFatal(pcch->nB_r13 == PCCH_Config_NB_r13__nB_r13_oneT, "el MAC coloca los avisos para nB = T\n");
  nb_mac_config_t c = {
    .sib1_periodo = 256 / repite,
    .sib1_inicio = repite == 16 ? celda % 2 : celda % (16 / repite) * 16,
    .si_ventana = 160, .si_cada = 4, .si_desfase = 10, .si_repeticion = 40,   /* lo que anuncia el SIB1 (asn1_msg_NB_IoT.c) */
    .si_bits = 680, .si = si->pdu_sib23,
    .css_g = (int)g[n->npdcch_StartSF_CSS_RA_r13],
    .rar_ventana = min_int(10240, ventana[rach->ra_ResponseWindowSize_r13] * periodo_css),   /* TS 36.321, 5.1.4 y 5.1.5 */
    .contencion = min_int(10240, contencion[rach->mac_ContentionResolutionTimer_r13] * periodo_css),
    .uss_rmax = 4, .uss_g = nb_ajustes()->uss_g8 ? 8 : 2,
    .ack_rep = 1 << n->numRepetitionsPerPreambleAttempt_r13,
    .nprach_periodo = nprach_periodo,
    .nprach_ocupa = nprach_inicio + 12,                               /* dos repeticiones de 5,6 ms */
    .msg3_mcs = nb_ajustes()->msg3_mcs,
    .tono_apartado = en_nprach ? nb_radio_tono_libre() : -1,
    .ul_adaptativa = nb_ajustes()->ul_adaptativa,
    .turno_sin_ack = nb_ajustes()->turno_sin_ack,
    .aviso_ciclo = 128 << pcch->defaultPagingCycle_r13, .aviso_rmax = 1 << pcch->npdcch_NumRepetitionPaging_r13,
    .inactividad = 1000 * nb_ajustes()->inactividad,
    /* O26: con los 80 ms de LTE se repetía antes de que el módem pudiera mandar su estado, y la conexión moría */
    .rlc = {500, nb_config()->srb1.poll_pdu, nb_config()->srb1.poll_byte, nb_config()->srb1.max_retx_threshold},
  };
  for (int i = 0; i < 3; i++)
    c.css_rmax[i] = 1 << r->nprach_Config_r13.nprach_ParametersList_r13.list.array[i < niveles ? i : 0]->npdcch_NumRepetitions_RA_r13;
  mac_nb_iniciar(&c);
}
