// Comprueba el receptor de bajada del UE simulado (nb/sim/ue_bajada.hpp) contra el transmisor real del eNB
// (nb/phy/dl): DCI con repeticiones, NPDSCH con y sin repeticiones, saltos por SIB1 y por SI. Sin eNB ni radio.
//   g++ -std=c++20 -O2 -Wall -Wextra nb/pruebas/ue.cpp -o /tmp/ue && /tmp/ue
#include <cstdio>
#include <cstring>
#include <random>
#include <vector>
#include "../phy/dl/transmisor.hpp"
#include "../sim/ue_bajada.hpp"

namespace {

// OFDM de una subtrama de la rejilla LTE (solo el PRB ancla lleva algo)
std::vector<int16_t> modular(const nb::sim::celda_dl &c, const std::vector<int32_t> &lte) {
  std::vector<int16_t> iq;
  for (int l = 0; l < 14; l++) {
    std::vector<std::complex<double>> x(size_t(c.fft));
    for (int k = 0; k < 12; k++) {
      const int f = c.inicio + k;
      int16_t v[2];
      std::memcpy(v, &lte[size_t(l * c.fft + f)], 4);
      for (int n = 0; n < c.fft; n++)
        x[size_t(n)] += std::complex<double>(v[0], v[1]) * std::polar(1.0, 2 * std::numbers::pi * double(f) * n / c.fft);
    }
    const int cp = l % 7 == 0 ? c.cp0 : c.cp;
    for (int n = -cp; n < c.fft; n++) {
      const auto z = x[size_t((n + c.fft) % c.fft)] / 8.0;
      iq.push_back(int16_t(std::lrint(z.real())));
      iq.push_back(int16_t(std::lrint(z.imag())));
    }
  }
  return iq;
}

struct caso {
  const char *nombre;
  long dci_en;   // subtrama en que se pide la DCI
  int rmax, campo, n_sf, n_rep, i_rep_nada, tbs, si_tras;   // si_tras: pide un SI tantas subtramas tras la DCI (-1: no)
};

int fallos = 0;

void probar(int n_rb, int prb, const caso &k, std::mt19937 &azar) {
  nb::dl::transmisor tx;
  const nb::sim::celda_dl c = nb::sim::celda_dl::de(n_rb, prb, 0);
  nb_dl_celda_t cel{};
  cel.pci = 0;
  cel.modo = 3;
  cel.amp = 1024;
  cel.n_rb = n_rb;
  cel.prb = prb;
  cel.fft = c.fft;
  cel.cp0 = c.cp0;
  cel.cp = c.cp;
  cel.escala = 1;
  cel.rel13_5 = 1;
  if (!tx.configurar(cel)) { printf("%s: configurar falló\n", k.nombre); fallos++; return; }
  std::vector<uint8_t> sib1(85), sib23(85), tb(size_t(k.tbs / 8));
  for (auto *v : {&sib1, &sib23, &tb})
    for (auto &b : *v) b = uint8_t(azar());
  tx.sib1(sib1.data(), 680, 10);

  nb::sim::receptor_bajada rx(c, 10, 680, 8);
  const uint16_t rnti = 0x0101;
  uint8_t dci[3] = {uint8_t(0x80 | (azar() & 0x3F)), uint8_t(azar()), uint8_t((azar() & 0xF8) | (k.campo << 1))};
  const int r = nb::sim::r_de_dci(k.campo, k.rmax);
  long dci_fin = -1, pedir_npdsch = -1;
  bool hecho = false;
  std::vector<int32_t> lte(size_t(14 * c.fft));
  for (long t = 0; t < 4000 && !hecho; t++) {
    const int trama = int(t / 10 % 1024), sf = int(t % 10);
    if (t % 640 == 10) tx.sib23(sib23.data(), 680, 8);                              // como el MAC: ventana de SI
    if (dci_fin >= 0 && k.si_tras >= 0 && t == dci_fin + k.si_tras) tx.sib23(sib23.data(), 680, 8);
    if (t == k.dci_en) tx.dci(rnti, dci, 23, r, 0);
    if (t == pedir_npdsch) tx.npdsch(NB_DL_DATOS, rnti, tb.data(), k.tbs, k.n_sf, k.n_rep);
    std::memset(lte.data(), 0, lte.size() * 4);
    tx.subtrama(trama, sf, nullptr, lte.data());
    const std::vector<int16_t> iq = modular(c, lte);
    if (t % 10 == 5) {
      const double q = nb::sim::correlacion_npss(nb::sim::demodulador(c)(iq.data(), sf));
      if (q < 0.999) { printf("%s: NPSS correlación %.4f en %ld\n", k.nombre, q, t); fallos++; return; }
    }
    for (const auto &d : rx.subtrama(t, iq.data(), [&](uint16_t x) { return x == rnti ? k.rmax : 0; })) {
      uint32_t esperado = (uint32_t(dci[0]) << 15) | (uint32_t(dci[1]) << 7) | (dci[2] >> 1);
      if (d.dci.rnti != rnti || d.dci.bits != esperado || d.r != r) {
        printf("%s: DCI mala rnti %04x bits %06x (esperado %06x) r %d\n", k.nombre, d.dci.rnti, d.dci.bits, esperado, d.r);
        fallos++;
        return;
      }
      dci_fin = d.fin;
      pedir_npdsch = d.fin + 5;   // el MAC empieza el NPDSCH 5 subtramas después
      rx.esperar(rnti, d.fin, 0, k.n_sf, k.n_rep, k.tbs);
    }
    if (const auto b = rx.npdsch()) {
      hecho = true;
      if (!b->ok || b->tb != tb) {
        printf("%s: NPDSCH %s (dci_fin %ld, subtramas %ld..%ld, SI %d)\n", k.nombre, b->ok ? "con datos cambiados" : "perdido",
               dci_fin, b->inicio, b->fin, b->si_excluidas);
        fallos++;
      } else {
        printf("%s: bien (DCI %ld, NPDSCH %ld..%ld, SI saltadas %d)\n", k.nombre, dci_fin, b->inicio, b->fin, b->si_excluidas);
      }
    }
  }
  if (!hecho) { printf("%s: no terminó (dci_fin %ld, incompletas %d)\n", k.nombre, dci_fin, rx.dci_incompletas()); fallos++; }
}

}  // namespace

int main() {
  std::mt19937 azar(7);
  const caso casos[] = {
    {"RAR-like R=2, 1 SF", 101, 16, 0, 1, 1, 0, 56, -1},
    {"R=4 USS, TBS 144 x4", 203, 4, 2, 1, 4, 0, 144, -1},
    {"R=1 USS, 2 SF x8", 303, 4, 0, 2, 8, 0, 256, -1},
    {"8 SF 680 bits", 403, 16, 1, 8, 1, 0, 680, -1},
    {"con SI en medio", 1001, 16, 0, 2, 4, 0, 328, 2},
    {"con SI justo al empezar", 1101, 4, 0, 1, 4, 0, 208, 5},
    {"cruza el SIB1 (trama 32)", 312, 16, 3, 10, 4, 0, 680, -1},
    {"NPSS, NSSS y NPBCH por medio", 3, 4, 2, 4, 2, 0, 256, -1},
  };
  for (const auto &k : casos) {
    probar(25, 22, k, azar);
    probar(6, 5, k, azar);
  }
  printf("%s\n", fallos ? "FALLA" : "PASA");
  return fallos ? 1 : 0;
}
