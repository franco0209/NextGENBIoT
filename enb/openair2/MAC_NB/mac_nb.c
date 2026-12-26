/* nextGeNBIot: une el MAC propio (nb/mac, con el RLC de cada módem) con la radio (nb/radio), que le da el turno en cada
 * subtrama, y con el control (nb/control). Solo lo usa el hilo de radio. */
#include <stdio.h>
#include "nb_mac.h"
#include "nb_ajustes.h"
#include "mac_nb.h"
#include "RRC/NB/codec_nb.h"
#include "RRC/NB/si_nb.h"
#include "nb_control.h"
#include "nb_registro.h"

#define VUELTA (1024 * 1024 * 10)   /* subtramas en las 1024 hipertramas */

static int aviso(const nb_mac_aviso_t *a, int n, uint8_t *pdu, int cabe) { return (int)nb_codec_aviso(pdu, (size_t)cabe, a, n); }
static void registro(const char *linea) { LOG_I(MAC, "%s\n", linea); }

void mac_nb_iniciar(const nb_mac_config_t *c)
{
  static const nb_mac_entorno_t entorno = {nb_control_msg3, nb_control_sube, nb_control_perdido, nb_control_inactivo, aviso, registro};
  nb_mac_iniciar(c, &entorno);
}

/* Msg1 y Msg3 inyectados para probar el acceso sin radio (docs/configuracion.md) */
static void ganchos(uint32_t sf, int trama_preambulo)
{
  static int msg1, msg3_hecho;
  const nb_ajustes_t *a = nb_ajustes();
  if (!nb_mac_toca_comun()) return;
  if ((a->fake_msg1_def && !msg1 && (int)sf >= a->fake_msg1) || (a->fake_msg1b_def && msg1 == 1 && (int)sf >= a->fake_msg1b)) {
    const int sfn = sf / 10 % 1024;
    msg1++;
    nb_mac_preambulo(5, 0, trama_preambulo >= 0 ? trama_preambulo : sfn, 0);
    printf("FAKE_MSG1 injected at subframe %u sfn %d preamble 5 ra_rnti %d\n", sf, sfn, (sfn >> 2) + 1);
  } else if (a->fake_msg3 && !msg3_hecho && nb_mac_espera_msg3()) {
    static const uint8_t pdu[11] = {0x00, 0x3a, 0x22, 0x24, 0x68, 0xac, 0xf1, 0x34, 0x40, 0x00, 0x00};
    msg3_hecho = 1;
    printf("FAKE_MSG3 injected at subframe %u\n", sf);
    nb_mac_bloque(0x0101, pdu, sizeof pdu);
  }
}

/* La radio, en cada subtrama t: entra lo recibido en ella y sale lo que hay que hacer cuatro después */
const nb_mac_orden_t *mac_nb_turno(uint32_t t, const nb_radio_recibido_t *r)
{
  const uint32_t sf = (t + 4) % VUELTA;
  if (r->medido) nb_mac_subida_medida(r->rnti_medido, r->snr_db, r->bien);
  nb_mac_abrir(sf);
  static uint32_t anterior;
  if (sf < anterior) LOG_I(MAC, "vuelta de la hipertrama\n");
  anterior = sf;

  for (int i = 0; i < r->n_preambulos; i++) {
    nb_mac_preambulo(r->preambulo[i], 0, r->trama_preambulo, 0);   /* el SIB2 no trae umbrales: todos, nivel de cobertura 0 */
    nb_mac_acceso_en_curso();
  }
  if (r->hay_ack) nb_mac_ack(r->rnti_ack, r->ack || nb_ajustes()->fake_msg3);
  if (r->bloque) nb_mac_bloque(r->rnti_bloque, r->bloque, r->bytes);
  ganchos(sf, r->trama_preambulo);

  static nb_mac_orden_t o;
  o = *nb_mac_cerrar();
  if (o.bajada.que == NB_MAC_MIB) o.bajada.pdu = nb_si_mib(sf / 10 % 1024, sf / 10240);
  if (o.bajada.que == NB_MAC_SIB1) o.bajada.pdu = nb_si_sib1(sf / 10240);
  return &o;
}
