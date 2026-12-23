// Detector NPRACH con otro módem subiendo datos a la vez por un tono vecino (ul_en_nprach, docs/mac.md).
// Lo compila y lo ejecuta nprach_vecino.py. Cada fila: cuánto más fuerte llegan los datos que el preámbulo, y por tono, los
// preámbulos perdidos o confundidos y los inventados (sin preámbulo, solo los datos).
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <random>
#include <span>
#include <vector>
#include "../../../nb/sim/ue_npusch.hpp"
extern "C" {
#include "nprach_actual.inc"
}
using namespace nb::sim;

static constexpr int PRUEBAS = 150, SF = 7680;

// Preámbulo de formato 0 (TS 36.211 10.1.6), con desviación de frecuencia
static void preambulo(std::vector<cd> &x, int desde, int n0, double amp, double cfo) {
  const int a0 = n0, a1 = a0 ^ 1, a2 = a1 < 6 ? a1 + 6 : a1 - 6, a3 = a2 ^ 1, salto[4] = {a0, a1, a2, a3};
  constexpr int GRUPO = 10752;
  for (int g = 0; g < 4; g++) {
    const double f = 1807.5e3 + (salto[g] - 24 + 0.5) * 3750 + cfo;
    for (int i = 0; i < GRUPO; i++) x[desde + g * GRUPO + i] += std::polar(amp, 2 * std::numbers::pi * std::fmod(f * i / FS, 1.0));
  }
}

int main(int argc, char **argv) {
  const double snr = argc > 1 ? atof(argv[1]) : 0;     // del preámbulo, dB en 3,75 kHz
  std::mt19937 az(7);
  std::normal_distribution<double> n(0, 1);
  std::uniform_real_distribution<double> u(0, 1);
  const int tonos[] = {3, 4, 6, 8, 11};
  nprach_tablas(0);
  static double yr[NPRACH_LEN], yi[NPRACH_LEN];
  const double amp = 100, ruido = amp * std::sqrt(FS / 3750 / 2 / std::pow(10, snr / 10));
  printf("preámbulo a %.0f dB de SNR; perdidos/inventados, en %%, con los datos por el tono:\n  datos ", snr);
  for (int t : tonos) printf("%12d", t);
  printf("\n");
  for (int db : {-100, 0, 10, 15, 20, 25, 30, 40}) {
    if (db < -50) printf("  ninguno"); else printf("  +%2d dB ", db);
    for (int t : tonos) {
      int mal = 0, inventados = 0;
      for (int k = 0; k < PRUEBAS; k++) {
        std::vector<uint8_t> tb(1000);
        for (auto &b : tb) b = az() & 1;
        npusch p; p.tono = t; p.n_ru = 10; p.trama = 0; p.subtrama = 0;
        static std::vector<cf> d;
        if (k % 25 == 0) d = transmitir(p, tb);        // los datos cambian cada 25 pruebas; el tramo, en todas
        const int corte = int(az() % 60) * SF, n0 = az() % 12, retardo = az() % 200;
        const double cfo_d = 400 * (u(az) - 0.5), cfo_p = 400 * (u(az) - 0.5), a = db < -50 ? 0 : amp * std::pow(10, db / 20.0);
        std::vector<cd> x(10 * SF);
        for (int i = 0; i < 10 * SF; i++) x[i] = a * cd(d[corte + i]) * std::polar(1.0, 2 * std::numbers::pi * cfo_d * i / FS) + ruido * cd(n(az), n(az));
        for (int con = 0; con < 2; con++) {
          if (con) preambulo(x, SF + retardo, n0, amp, cfo_p);
          double pico = 0; for (auto &z : x) pico = std::max({pico, std::abs(z.real()), std::abs(z.imag())});
          const double g = std::min(1.0, 32000 / pico);
          std::vector<int16_t> iq(20 * SF);
          for (int i = 0; i < 10 * SF; i++) { iq[2 * i] = int16_t(std::lrint(g * x[i].real())); iq[2 * i + 1] = int16_t(std::lrint(g * x[i].imag())); }
          double e[4][48], mediana;
          nprach_diezmar(iq.data(), 10 * SF, SF, yr, yi);
          nprach_energias(yr, yi, e);
          int lista[NPRACH_MAX]; double suma[NPRACH_MAX];
          const int n = nprach_decidir(e, 0, 12, lista, suma, &mediana), r = n ? lista[0] : -1;
          if (con) mal += r != n0; else inventados += r >= 0;
        }
      }
      printf("   %4.0f /%4.0f", 100.0 * mal / PRUEBAS, 100.0 * inventados / PRUEBAS);
    }
    printf("\n"); fflush(stdout);
  }
}
