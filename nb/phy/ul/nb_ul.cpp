// nextGeNBIot, núcleo propio: interfaz en C del receptor NPUSCH (nb_ul.h).
#include "nb_ul.h"
#include <cstring>
#include "npusch.hpp"

namespace {
nb::phy::receptor_npusch_nb receptor;
nb::concesion actual;
int faltan = 0;
std::vector<uint8_t> bits;
}  // namespace

int nb_ul_muestreo(int muestras) {
  if (muestras != 7680 && muestras != 1920) return -1;
  if (muestras != receptor.muestras()) {
    receptor = nb::phy::receptor_npusch_nb(muestras);
    faltan = 0;
  }
  return 0;
}

void nb_ul_empezar(const nb_ul_concesion_t *c) {
  actual = {};
  actual.formato = c->formato; actual.tono = c->tono; actual.qm = c->qm; actual.n_ru = c->n_ru; actual.rep = c->rep;
  actual.rv = c->rv; actual.rnti = c->rnti; actual.pci = c->pci; actual.tbs = c->tbs; actual.nuevo = !c->retransmision;
  faltan = actual.subtramas();
  receptor.empezar(actual);
}

int nb_ul_subtrama(const int16_t *iq, int trama, int sf, nb_ul_resultado_t *r) {
  if (faltan <= 0) return 0;
  receptor.subtrama(iq, trama, sf);
  faltan--;
  const bool ok = receptor.resultado(bits);
  if (!ok && faltan > 0) return 0;
  faltan = 0;
  std::memset(r, 0, sizeof *r);
  r->recibido = ok;
  r->snr_db = receptor.snr_db();
  r->cfo_hz = receptor.cfo_hz();
  if (actual.formato == 2) r->ack = !bits.empty() && bits[0];
  else if (ok)
    for (size_t i = 0; i < bits.size() && i < 8 * sizeof r->bloque; i++) r->bloque[i / 8] |= uint8_t(bits[i] << (7 - i % 8));
  return 1;
}
