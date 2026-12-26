/* nextGeNBIot: configura el MAC y la radio con lo que anuncia la información de sistema. */
#include "nb_mac.h"
#include "nb_radio.h"
#include "nb_config.h"
#include "mac_nb.h"
#include "RRC/NB/codec_si_nb.h"
#include "RRC/NB/si_nb.h"

static int min_int(int a, int b) { return a < b ? a : b; }

void mac_nb_configurar(void)
{
  /* los valores de las listas del SIB2 */
  static const int periodo[8] = {40, 80, 160, 240, 320, 640, 1280, 2560}, desplaza[7] = {0, 12, 24, 36, 2, 18, 34};
  static const int ventana[8] = {2, 3, 4, 5, 6, 7, 8, 10}, contencion[8] = {1, 2, 3, 4, 8, 16, 32, 64};   /* periodos del NPDCCH */
  static const double g[8] = {1.5, 2, 4, 8, 16, 32, 48, 64};
  const nb_config_t *n = nb_config();
  const nb_ajustes_t *a = nb_ajustes();

  const int nprach_periodo = periodo[n->sib.nprach_Periodicity], nprach_inicio = 8 << n->sib.nprach_StartTime;
  const int rmax = 1 << n->sib.npdcch_NumRepetitions_RA;
  nb_radio_acceso(nprach_periodo, nprach_inicio, desplaza[n->sib.nprach_SubcarrierOffset], 12 * (n->sib.nprach_NumSubcarriers + 1),
                  rmax, NB_SI_SIB1);

  const int css = (int)(rmax * g[n->sib.npdcch_StartSF_CSS_RA]);   /* subtramas entre dos comienzos del espacio de búsqueda */
  const int repite = 4 << NB_SI_SIB1 % 3;                          /* el SIB1: TS 36.213, tablas 16.4.1.3-3 y -4 */
  const nb_mac_config_t c = {
    .sib1_periodo = 256 / repite,
    .sib1_inicio = repite == 16 ? n->Nid_cell % 2 : n->Nid_cell % (16 / repite) * 16,
    .si_ventana = NB_SI_VENTANA, .si_cada = NB_SI_PERIODO / NB_SI_VENTANA, .si_desfase = 10 * NB_SI_DESFASE,
    .si_repeticion = 10 * NB_SI_CADA, .si_bits = 8 * NB_SI_BYTES, .si = nb_si_sib23(),
    .css_rmax = {rmax, rmax, rmax},                                /* un solo nivel de cobertura */
    .css_periodo = css,
    .rar_ventana = min_int(10240, ventana[n->sib.rach_raResponseWindowSize] * css),   /* TS 36.321, 5.1.4 y 5.1.5 */
    .contencion = min_int(10240, contencion[n->sib.rach_macContentionResolutionTimer] * css),
    .uss_rmax = 4, .uss_g = a->uss_g8 ? 8 : 2,                     /* lo que dice el Msg4 (codec_nb.c) */
    .nprach_periodo = nprach_periodo,
    .nprach_ocupa = nprach_inicio + 12,                            /* dos repeticiones de 5,6 ms */
    .msg3_mcs = a->msg3_mcs,
    .tono_apartado = a->ul_en_nprach ? nb_radio_tono_libre() : -1,
    .ul_adaptativa = a->ul_adaptativa,
    .turno_sin_ack = a->turno_sin_ack,
    .aviso_ciclo = 128 << n->sib.pcch_defaultPagingCycle, .aviso_rmax = a->paging ? a->paging : 1,
    .inactividad = 1000 * a->inactividad,
    /* O26: con los 80 ms de LTE se repetía antes de que el módem pudiera mandar su estado, y la conexión moría */
    .rlc = {500, n->srb1.poll_pdu, n->srb1.poll_byte, n->srb1.max_retx_threshold},
  };
  mac_nb_iniciar(&c);
}
