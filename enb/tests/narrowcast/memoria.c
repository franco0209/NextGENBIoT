/* nextGeNBIot: se enlaza con los objetos reales del eNB mediante --wrap=main. */
#include <assert.h>
#include <stdint.h>
#include <string.h>
#include <sys/types.h>
#include "../../openair3/SCTP/sctp_peer.h"
#include "LAYER2/MAC/defs_NB_IoT.h"
#include "LAYER2/MAC/proto_NB_IoT.h"
#include "LAYER2/MAC/extern_NB_IoT.h"
#include "LAYER2/MAC/ra_sizes.h"

#include "PHY/defs.h"
#include "PHY/extern.h"
#include "SCHED/defs.h"
#include "../../targets/RT/USER/stats.h"
#include "UTIL/MEM/mem_block.h"

#include "../../openair2/RRC/LITE/ccch_nb.h"

static void test_ra_sizes(void)
{
  assert(nb_msg3_units(0) == 4);
  assert(nb_msg3_units(3) == 2);
  const unsigned delays[] = {21, 25, 41, 73};
  for (unsigned i = 0; i < 4; ++i) assert(nb_msg3_delay(i) == delays[i]);

  uint32_t index = 99;
  const unsigned max = get_max_tbs(5);
  assert(nb_msg4_tbs(0, 5, &index) == 0 && index == 99);
  assert(nb_msg4_tbs(max + 1, 5, &index) == 0 && index == 99);
  assert(nb_msg4_tbs(max, 5, &index) == max && index == 7);
  assert(nb_msg4_tbs(18, 5, &index) >= 18 && index < 7);
}

static void test_sctp_peer(void)
{
  uint16_t port = 0;
  union sctp_peer peer = {.v4 = {.sin_family = AF_INET, .sin_port = htons(36412)}};
  assert(sctp_peer_port(&peer, sizeof(peer.v4), &port) == 0 && port == htons(36412));
  assert(sctp_peer_port(&peer, sizeof(peer.v4) - 1, &port) < 0);
  peer.v6 = (struct sockaddr_in6){.sin6_family = AF_INET6, .sin6_port = htons(12345)};
  assert(sctp_peer_port(&peer, sizeof(peer.v6), &port) == 0 && port == htons(12345));
  assert(sctp_peer_port(&peer, sizeof(peer.v4), &port) < 0);
  assert(sctp_peer_port(&peer, sizeof(peer) + 1, &port) < 0);
  peer.addr.sa_family = AF_UNSPEC;
  assert(sctp_peer_port(&peer, sizeof(peer), &port) < 0);
}

/* SDU del Msg3 simulado, 72 bits tras retirar la cabecera MAC y PHR/DVI. */
static void test_msg3(void)
{
  const uint8_t sdu[] = {0x22, 0x24, 0x68, 0xac, 0xf1, 0x34, 0x40, 0, 0};
  assert(!nb_decode_msg3(NULL, sizeof(sdu)));
  for (size_t n = 0; n < sizeof(sdu); ++n)
    assert(!nb_decode_msg3(sdu, n));
  UL_CCCH_Message_NB_t *msg = nb_decode_msg3(sdu, sizeof(sdu));
  assert(msg);
  const RRCConnectionRequest_NB_r13_IEs_t *request =
      &msg->message.choice.c1.choice.rrcConnectionRequest_r13.criticalExtensions.choice.rrcConnectionRequest_r13;
  const uint8_t expected[] = {0x12, 0x34, 0x56, 0x78, 0x9a};
  assert(request->ue_Identity_r13.present == InitialUE_Identity_PR_randomValue);
  assert(request->ue_Identity_r13.choice.randomValue.size == sizeof(expected));
  assert(!memcmp(request->ue_Identity_r13.choice.randomValue.buf, expected, sizeof(expected)));
  assert(request->establishmentCause_r13 == 1);
  ASN_STRUCT_FREE(asn_DEF_UL_CCCH_Message_NB, msg);
}

/* Las estadísticas y la baja deben funcionar sin los canales de LTE. */
static void test_sin_lte(void)
{
  static PHY_VARS_eNB enb;
  PHY_VARS_eNB *portadoras[] = { &enb };
  PHY_VARS_eNB **instancias[] = { portadoras };
  PHY_vars_eNB_g = instancias;
  enb.UE_stats[0].crnti = 0x101;
  enb.UE_stats[0].dlsch_NAK[7][7] = 1;
  enb.UE_stats[0].ulsch_errors[7] = 1;
  reset_stats(NULL, 0);
  assert(!enb.UE_stats[0].dlsch_NAK[7][7] && !enb.UE_stats[0].ulsch_errors[7]);
  assert(mac_phy_remove_ue(0, 0x101) == 0);
  assert(!enb.UE_stats[0].crnti);
  PHY_vars_eNB_g = NULL;
}

int __wrap_main(void)
{
  test_sctp_peer();
  test_ra_sizes();
  test_msg3();
  test_sin_lte();
  static mem_block_t *blocks[65537];
  for (int pass = 0; pass < 2; ++pass) {
    pool_buffer_init();
    /* 4096 iniciales, hasta 16 veces esa cantidad y después la clase siguiente. */
    for (int i = 0; i <= 65536; ++i) {
      blocks[i] = get_free_mem_block(63, __func__);
      assert(blocks[i] && blocks[i]->data && blocks[i]->pool_id == (i == 65536));
      blocks[i]->data[62] = (uint8_t)i;
    }
    for (int i = 0; i <= 65536; ++i) {
      assert(blocks[i]->data[62] == (uint8_t)i);
      free_mem_block(blocks[i], __func__);
    }
    for (int i = 0; i < 65536; ++i) {
      mem_block_t *b = get_free_mem_block(63, __func__);
      assert(b == blocks[i]);
      free_mem_block(b, __func__);
    }
    for (int i = 0; i < 33; ++i) {
      mem_block_t *b = get_free_mem_block(262144, __func__);
      assert(b && b->pool_id == 12 && b->data);
      b->data[262143] = (uint8_t)i;
      blocks[i] = b;
    }
    for (int i = 0; i < 33; ++i) {
      assert(blocks[i]->data[262143] == i);
      free_mem_block(blocks[i], __func__);
    }
    pool_buffer_clean(0);
  }
  return 0;
}
