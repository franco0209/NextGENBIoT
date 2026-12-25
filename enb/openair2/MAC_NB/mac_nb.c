/* nextGeNBIot: une el MAC propio (nb/mac) con la radio (nb/radio), que le da el turno en cada subtrama, y con RLC, PDCP y
 * RRC. Solo lo usa el hilo de radio. */
#include <string.h>
#include "nb_mac.h"
#include "nb_ajustes.h"
#include "mac_nb.h"
#include "openair2/RRC/LITE/proto_NB_IoT.h"
#include "LAYER2/RLC/rlc.h"
#include "LAYER2/PDCP_v10.1.0/pdcp.h"
#include "RRC/L2_INTERFACE/openair_rrc_L2_interface.h"
#include "RRC/NB/codec_nb.h"
#include "UTIL/LOG/log.h"
#include "assertions.h"
#include "intertask_interface.h"

#define VUELTA (1024 * 1024 * 10)   /* subtramas en las 1024 hipertramas */
#define SRB1BIS 3

extern unsigned char NB_eNB_INST;  /* lo nombra PROTOCOL_CTXT_SET_BY_MODULE_ID */

static struct { frame_t trama; sub_frame_t sf; } ahora;

static int rlc_pendiente(uint16_t rnti, int cabe)
{
  return mac_rlc_status_ind(0, rnti, 0, ahora.trama, ahora.sf, 1, 0, SRB1BIS, cabe).bytes_in_buffer;
}
static int rlc_saca(uint16_t rnti, int cabe, uint8_t *pdu)
{
  return mac_rlc_data_req(0, rnti, 0, ahora.trama, 1, 0, SRB1BIS, cabe, (char *)pdu);
}
static void rlc_llega(uint16_t rnti, int lcid, const uint8_t *pdu, int n)
{
  mac_rlc_data_ind(0, rnti, 0, ahora.trama, 1, 0, lcid, (char *)pdu, n, 1, NULL);
}
static const uint8_t *msg3(uint16_t rnti, const uint8_t *ccch, int n)
{
  mac_rrc_data_ind(0, 0, ahora.trama, ahora.sf, rnti, CCCH, ccch, n, 1, 0, 0);
  return mac_rrc_msg3_ind_NB_IoT((uint8_t *)ccch, rnti, n);
}
static void perdido(uint16_t rnti)
{
  MessageDef *m = itti_alloc_new_message(TASK_MAC_ENB, RRC_MAC_UE_PERDIDO);
  RRC_MAC_UE_PERDIDO(m).rnti = rnti;
  itti_send_msg_to_task(TASK_RRC_ENB, 0, m);
}
static void inactivo(uint16_t rnti)
{
  MessageDef *m = itti_alloc_new_message(TASK_MAC_ENB, RRC_MAC_UE_INACTIVO);
  RRC_MAC_UE_INACTIVO(m).rnti = rnti;
  itti_send_msg_to_task(TASK_RRC_ENB, 0, m);
}
static int aviso(const nb_mac_aviso_t *a, int n, uint8_t *pdu, int cabe) { return (int)nb_codec_aviso(pdu, (size_t)cabe, a, n); }
static void registro(const char *linea) { LOG_I(MAC, "%s\n", linea); }

void mac_nb_iniciar(const nb_mac_config_t *c)
{
  static const nb_mac_entorno_t entorno = {rlc_pendiente, rlc_saca, rlc_llega, msg3, perdido, inactivo, aviso, registro};
  nb_mac_iniciar(c, &entorno);
}

/* Capa 2: memoria, RLC y PDCP */
void mac_nb_l2_iniciar(void)
{
  AssertFatal(rlc_module_init() == 0, "no arranca RLC\n");
  rrc_rlc_register_rrc(rrc_data_ind, NULL);
  pdcp_layer_init();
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
  ahora.trama = t / 10 % 1024;
  ahora.sf = t % 10;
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

  protocol_ctxt_t ctxt;
  PROTOCOL_CTXT_SET_BY_MODULE_ID(&ctxt, 0, ENB_FLAG_YES, NOT_A_RNTI, sf / 10 % 1024, sf % 10, 0);
  pdcp_run(&ctxt);

  static nb_mac_orden_t o;
  uint8_t n;
  o = *nb_mac_cerrar();
  if (o.bajada.que == NB_MAC_MIB) o.bajada.pdu = get_NB_IoT_MIB(0, sf / 10 % 1024, sf / 10240, &n);
  if (o.bajada.que == NB_MAC_SIB1) o.bajada.pdu = get_NB_IoT_SIB1(0, 0, sf / 10240, &n);
  return &o;
}
