// nextGeNBIot, núcleo propio: interfaz en C de la bajada NB-IoT (nb_dl.h). Una celda por proceso.
#include "nb_dl.h"
#include "transmisor.hpp"

namespace {
nb::dl::transmisor tx;
nb::dl::bajada &celda = tx.senales();
std::span<uint8_t> bits(uint8_t *p, int n) { return {p, size_t(n > 0 ? n : 0)}; }
}  // namespace

int nb_dl_configurar(const nb_dl_celda_t *c) { return c && tx.configurar(*c) ? 0 : -1; }
int nb_dl_configurada(void) { return tx.configurada(); }
void nb_dl_sib1(const uint8_t *pdu, int tbs, int info) { tx.sib1(pdu, tbs, info); }
void nb_dl_sib23(const uint8_t *pdu, int tbs, int nsf) { tx.sib23(pdu, tbs, nsf); }
void nb_dl_dci(uint16_t rnti, const uint8_t *pdu, int bits, int rep, int desde_k0) { tx.dci(rnti, pdu, bits, rep, desde_k0); }
void nb_dl_npdsch(int canal, uint16_t rnti, const uint8_t *pdu, int tbs, int nsf, int rep) {
  if (canal == NB_DL_RAR || canal == NB_DL_DATOS) tx.npdsch(canal, rnti, pdu, tbs, nsf, rep);
}
void nb_dl_npdsch_cancelar(int canal) {
  if (canal == NB_DL_RAR || canal == NB_DL_DATOS) tx.cancelar(canal);
}
void nb_dl_npdsch_rnti(int canal, uint16_t rnti) {
  if (canal == NB_DL_RAR || canal == NB_DL_DATOS) tx.rnti(canal, rnti);
}
int nb_dl_subtrama(int trama, int sf, const uint8_t *mib, int32_t *lte) {
  return tx.configurada() ? tx.subtrama(trama, sf, mib, lte) : -1;
}
void nb_dl_npss(nb_dl_prb_t *g) { celda.npss(*g); }
void nb_dl_nsss(nb_dl_prb_t *g, int trama) { celda.nsss(*g, trama); }
void nb_dl_nrs(nb_dl_prb_t *g, int sf) { celda.nrs(*g, sf); }
void nb_dl_crs_lte(nb_dl_prb_t *g, int sf, int solo_simbolo0) { celda.crs_lte(*g, sf, solo_simbolo0 != 0); }
void nb_dl_npbch(nb_dl_prb_t *g, const uint8_t *mib, int trama, int rel13_5) { celda.npbch(*g, mib, trama, rel13_5 != 0); }

void nb_dl_codificar_npdsch(const uint8_t *tb, int bytes, uint8_t *e, int n) {
  nb::dl::bajada::codificar_npdsch({tb, size_t(bytes)}, bits(e, n));
}
void nb_dl_codificar_dci(const uint8_t *dci, int nbits, uint16_t rnti, uint8_t *e, int n) {
  nb::dl::bajada::codificar_dci({dci, size_t((nbits + 7) / 8)}, nbits, rnti, bits(e, n));
}
uint32_t nb_dl_cinit_npdsch(int rnti, int trama, int sf, int sib_rel13_5) {
  return celda.cinit_npdsch(rnti, trama, sf, sib_rel13_5 != 0);
}
uint32_t nb_dl_cinit_npdcch(int sf) { return celda.cinit_npdcch(sf); }
void nb_dl_aleatorizar(const uint8_t *e, uint8_t *s, int n, uint32_t c_init) { nb::dl::bajada::aleatorizar(e, s, n, c_init); }
int nb_dl_mapear(nb_dl_prb_t *g, const uint8_t *b, int l_inicio, int k0, int k1) {
  return celda.mapear(*g, b, l_inicio, k0, k1);
}
void nb_dl_colocar(const nb_dl_prb_t *g, int sf, int32_t *lte) { celda.colocar(*g, sf, lte); }
