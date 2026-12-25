/*
 * nextGeNBIot (2026): ajustes NB-IoT vigentes y sus valores por defecto (ver nb_ajustes.h).
 *
 * Los valores por defecto son los de la configuración probada al aire el 16-12-2026 (fork 8bb4c94 con
 * compose.fix21.yaml de Narrowcast-NB): standalone, escala TX 2, adelanto de 4 subtramas, Msg3 a +1807,5 kHz,
 * CFO 0, USS G = 8, CP-CIoT, segundo decodificador turbo, SIB Rel-13.5. Los ganchos de prueba vienen apagados.
 * fix16 y su supervisor ya no son ajustes: están siempre (E4c).
 */
#include <stdio.h>
#include "nb_ajustes.h"

nb_ajustes_t nb_ajustes_vigentes = {
  .opmode = 3,
  .lte_crs = 0,
  .rel13_5 = 1,
  .tx_shift = 2,
  .tx_lead4 = 1,
  .ul_receptor = 1,       /* docs/subida.md; sin validar en campo: ul_receptor = "heredado" vuelve al de fix21 */
  .ul_cfo = 0.0,
  .ul_en_nprach = 0,      /* sin probar con un modem real */
  .ul_adaptativa = 0,     /* sin probar con un modem real */
  .turno_sin_ack = 0,     /* sin probar con un modem real */
  .turbo2 = 1,
  .ul_dump = NULL,
  .ul_dump_max = 4000,
  .uss_g8 = 1,
  .cp_ciot = 1,
  .msg3_mcs = 2,
  .inactividad = 0, .paging = 0,   /* sin probar con un modem real */
  .fake_msg1_def = 0,
  .fake_msg1 = 0,
  .fake_msg1b_def = 0,
  .fake_msg1b = 0,
  .hsfn_inicial = 0,
  .fake_msg3 = 0,
};

void nb_ajustes_registrar(void)
{
  const nb_ajustes_t *a = &nb_ajustes_vigentes;
  static const char *const modos[] = { "inband", "?", "guardband", "standalone" };
  printf("[nextGeNBIot] ajustes NB-IoT: modo=%s crs=%d rel13_5=%d tx_shift=%d tx_lead4=%d ul_cfo=%g "
         "turbo2=%d uss_g8=%d cp_ciot=%d msg3_mcs=%d ul_receptor=%s ul_en_nprach=%d ul_adaptativa=%d turno_sin_ack=%d inactividad=%d paging=%d volcado_ul=%s",
         (a->opmode >= 0 && a->opmode <= 3) ? modos[a->opmode] : "?", a->lte_crs, a->rel13_5, a->tx_shift,
         a->tx_lead4, a->ul_cfo, a->turbo2, a->uss_g8, a->cp_ciot,
         a->msg3_mcs, a->ul_receptor == 0 ? "heredado" : a->ul_receptor == 1 ? "nuevo" : "ambos", a->ul_en_nprach, a->ul_adaptativa, a->turno_sin_ack,
         a->inactividad, a->paging, a->ul_dump ? a->ul_dump : "no");
  if (a->fake_msg1_def || a->fake_msg1b_def || a->hsfn_inicial || a->fake_msg3)
    printf(" PRUEBA: msg1_falso=%d msg1b_falso=%d hsfn_inicial=%d msg3_falso=%d",
           a->fake_msg1_def ? a->fake_msg1 : -1, a->fake_msg1b_def ? a->fake_msg1b : -1, a->hsfn_inicial, a->fake_msg3);
  printf("\n");
}
