// nextGeNBIot: concesiones de subida (nb/mac/subida.hpp), con el receptor de verdad (nb/phy/ul) y el canal simulado. Unos 15 s:
//   g++ -std=c++20 -O3 -march=haswell -ffast-math nb/pruebas/concesion.cpp nb/phy/ul/nb_ul.cpp
// (las reglas no dependen de -ffast-math; el receptor se compila siempre así)
#include <cstdio>
#include <cstdlib>
#include "../mac/subida.hpp"
#include "../phy/ul/nb_ul.h"
#include "../sim/canal.hpp"
#include "../sim/ue_npusch.hpp"

static int fallos = 0;
#define CIERTO(c) do { if (!(c)) { printf("línea %d: no se cumple %s\n", __LINE__, #c); fallos++; } } while (0)

static nb::sim::generador_canal g(7);

// Bloques perdidos de n
static int perdidos(int tbs, int n_ru, double snr, int n) {
  int mal = 0;
  for (int i = 0; i < n; i++) {
    std::vector<uint8_t> tb(size_t(tbs), 0);
    for (auto &b : tb) b = g.azar()() & 1;
    nb_ul_concesion_t c{};
    c.formato = 1; c.tono = 11; c.qm = 2; c.n_ru = n_ru; c.rep = 1; c.rnti = 0x101; c.tbs = tbs;
    nb::sim::npusch p;
    p.tono = 11; p.n_ru = n_ru;
    nb::sim::canal ch;
    ch.snr_db = snr; ch.cfo = 50; ch.retardo = 10;
    const auto iq = g.pasar(nb::sim::transmitir(p, tb), ch, size_t(p.subtramas()) * nb::sim::SUBTRAMA);
    nb_ul_resultado_t r{};
    nb_ul_empezar(&c);
    for (int s = 0; s < p.subtramas(); s++)
      if (nb_ul_subtrama(&iq[size_t(s) * 2 * nb::sim::SUBTRAMA], s / 10, s % 10, &r)) break;
    mal += !r.recibido;
  }
  return mal;
}

int main() {
  using namespace nb::mac;
  // Sin medida, la de siempre: el MCS más bajo en que cabe
  auto c = concesion(60, {});
  CIERTO(c.mcs == 3 && c.i_ru == 7 && c.tbs == 568 && c.n_ru == 10);
  c = concesion(1500, {});
  CIERTO(c.mcs == 6 && c.i_ru == 7 && c.tbs == 1000);
  c = concesion(0, {});
  CIERTO(c.mcs == 3 && c.i_ru == 0);
  // Con buena señal, lo más corto que admite un tono
  c = concesion(125, 40);
  CIERTO(c.mcs == 10 && c.n_ru == 6 && c.tbs == 1000);
  for (int bytes = 1; bytes <= 125; bytes++) {
    int antes = 0;
    for (double s = -20; s <= 40; s += 0.5) {
      const auto k = concesion(bytes, s);
      CIERTO(k.tbs >= 8 * bytes && k.tbs <= BITS_MAX && k.tbs != BITS_MSG3);
      CIERTO(k.mcs >= MCS_MIN && k.mcs <= MCS_MAX && N_RU[size_t(k.i_ru)] == k.n_ru);
      CIERTO(!antes || k.n_ru <= antes);                             // con más señal nunca dura más
      antes = k.n_ru;
    }
    CIERTO(antes <= concesion(bytes, {}).n_ru);
  }
  // La medida baja de golpe y sube despacio
  nb::mac::Senal senal;
  senal.medida(30, true);
  CIERTO(nb::mac::concesion(125, senal.snr()).n_ru == 6);
  senal.medida(5, true);
  CIERTO(nb::mac::concesion(125, senal.snr()).n_ru == 10);
  senal.medida(30, true);
  CIERTO(nb::mac::concesion(125, senal.snr()).n_ru == 10);
  senal.olvidar();
  senal.medida(30, false);                                       // un bloque perdido no es una medida
  CIERTO(nb::mac::concesion(60, senal.snr()).n_ru == 10);
  Senal s;
  s.medida(20, true); s.medida(0, false);
  CIERTO(*s.snr() == 14);

  // Cada tamaño que se puede conceder llega a la SNR que se le supone
  int vistos = 0, peor = 0;
  for (int m = MCS_MIN; m <= MCS_MAX; m++)
    for (int i = 0; i < 8; i++) {
      const int t = TBS[m - MCS_MIN][i], ru = N_RU[size_t(i)];
      if (t > BITS_MAX || t == BITS_MSG3) continue;
      const int mal = perdidos(t, ru, snr_necesaria(t, ru), 60);
      vistos++; peor = std::max(peor, mal);
      if (mal > 12) { printf("MCS %d, %d RU, %d bits a %.1f dB: %d de 60 perdidos\n", m, ru, t, snr_necesaria(t, ru), mal); fallos++; }
    }
  if (!fallos) printf("concesion PASS (%d tamaños; el peor pierde %d de 60 en su límite, sin margen)\n", vistos, peor);
  return fallos != 0;
}
