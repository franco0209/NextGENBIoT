// nextGeNBIot: transmisor NPUSCH de un UE simulado, escrito desde la especificación (TS 36.211 10.1.3-10.1.5 y
// TS 36.212 6.3.2), sin usar nada del receptor. Formatos 1 y 2, un tono, 15 kHz.
#pragma once
#include <array>
#include <bit>
#include <cmath>
#include <complex>
#include <numbers>
#include "../comun/secuencias.hpp"
#include "../comun/turbo.hpp"

namespace nb::sim {

using cf = std::complex<float>;
using cd = std::complex<double>;

inline constexpr double FS = 7.68e6;
inline constexpr int SUBTRAMA = 7680, FFT = 512;

struct npusch {
  int formato = 1;         // 1 = datos, 2 = ACK/NACK
  int tono = 0;            // 0..11
  int qm = 2;              // 1 = BPSK, 2 = QPSK (formato 1)
  int n_ru = 1;            // unidades de recurso
  int rep = 1;             // repeticiones
  int rv = 0;              // índice de redundancia de la primera (0 o 2)
  int rnti = 0x101, pci = 0;
  int trama = 0, subtrama = 0;   // donde empieza
  double f_portadora = 1807.5e3; // centro de la portadora NB-IoT respecto a la LTE
  int subtramas() const { return (formato == 1 ? 8 * n_ru : 2) * rep; }
};

// w(n) de la tabla 10.1.4.1.1-1: filas de Hadamard; el signo es la paridad de u & n
inline int w_dmrs(int u, int n) { return std::popcount(unsigned(u & (n % 16))) & 1 ? -1 : 1; }

// Devuelve la señal en banda base a 7,68 MS/s, de amplitud 1. tb: bits del bloque (formato 1) o {ack} (formato 2).
inline std::vector<cf> transmitir(const npusch &p, std::span<const uint8_t> tb) {
  const int simb_datos = p.formato == 1 ? 6 : 4, ranuras = 2 * p.subtramas() / p.rep;
  const int qm = p.formato == 1 ? p.qm : 1, G = simb_datos * ranuras * qm;
  const double r2 = std::numbers::sqrt2 / 2;

  std::vector<uint8_t> bits;                                        // tras el código de canal, sin adaptar la tasa
  if (p.formato == 1) {
    bits.assign(tb.begin(), tb.end());
    const uint32_t crc = crc24a(bits);
    for (int i = 23; i >= 0; i--) bits.push_back((crc >> i) & 1);
    bits = codificar_turbo(bits);
  }
  // DMRS: r(n) = (1+j)/√2 (1-2c(n)) w(n mod 16), c_init = 35; u = PCI mod 16, sin salto de grupo
  const auto c_dmrs = secuencia_gold(35, size_t(ranuras * p.rep));

  std::vector<cf> x;
  x.reserve(size_t(p.subtramas()) * SUBTRAMA);
  const double semi = 2 * std::numbers::pi * (p.tono - 6 + 0.5) * 15e3 / FS;   // rad por muestra del tono
  const double port = 2 * std::numbers::pi * p.f_portadora / FS;
  const double rho = std::numbers::pi / (qm == 1 ? 2 : 4);
  double phi = 0;                                                   // φ̂ acumulada (10.1.5)
  int l_total = 0;

  for (int r = 0; r < p.rep; r++) {
    const int abs_sf = p.trama * 10 + p.subtrama + r * ranuras / 2; // primera subtrama de esta repetición
    const uint32_t c_init = (uint32_t(p.rnti) << 14) + (uint32_t(abs_sf / 10 % 2) << 13) + (uint32_t(abs_sf % 10) << 9) + p.pci;
    const auto c = secuencia_gold(c_init, size_t(G));
    std::vector<int> pos;
    if (p.formato == 1) pos = adaptar_tasa(int(tb.size()) + 24, G, (p.rv + 2 * r) % 4);
    int ib = 0;
    auto bit = [&] { const uint8_t b = (p.formato == 1 ? bits[pos[ib]] : tb[0]) ^ c[ib]; ib++; return b; };

    for (int s = 0; s < ranuras; s++) {
      const int n_dmrs = r * ranuras + s;
      for (int l = 0; l < 7; l++, l_total++) {
        cd a;
        const bool piloto = p.formato == 1 ? l == 3 : (l >= 2 && l <= 4);
        if (piloto) {
          // formato 2: r(3n+m) = w̄(m) r(n), con w̄ elegida por Σ c(8 n_s + i) 2^i mod 3, c_init = PCI
          double v = (1 - 2 * c_dmrs[n_dmrs]) * w_dmrs(p.pci % 16, n_dmrs);
          cd giro = 1;
          if (p.formato == 2) {
            const int ns = (2 * abs_sf + s) % 20;
            const auto cc = secuencia_gold(uint32_t(p.pci), size_t(8 * ns + 8));
            int suma = 0;
            for (int i = 0; i < 8; i++) suma += cc[8 * ns + i] << i;
            giro = std::polar(1.0, 2 * std::numbers::pi / 3 * ((suma % 3) * (l - 2) % 3));
          }
          a = cd(r2, r2) * v * giro;
        } else if (qm == 1) {
          const double v = 1 - 2 * bit();
          a = cd(r2, r2) * v;                                       // BPSK (7.1.1)
        } else {
          const double i = 1 - 2 * bit(), q = 1 - 2 * bit();
          a = cd(i, q) * r2;                                        // QPSK (7.1.2)
        }
        const int cp = l == 0 ? 40 : 36;                            // 160 y 144 Ts
        if (l_total > 0) phi += semi * (FFT + cp);
        a *= std::polar(1.0, rho * (l_total % 2) + phi);
        // La portadora es continua desde el comienzo de la trama en la que empieza la transmisión
        cd z = a * std::polar(1.0, std::fmod(port * (double(p.subtrama) * SUBTRAMA + double(x.size())), 2 * std::numbers::pi) - semi * cp);
        const cd paso = std::polar(1.0, semi + port);
        for (int m = -cp; m < FFT; m++, z *= paso) x.push_back(cf(z));
      }
    }
  }
  return x;
}

}  // namespace nb::sim
