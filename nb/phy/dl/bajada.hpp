// nextGeNBIot, núcleo propio: bajada NB-IoT de una celda, escrita desde TS 36.211 (10.2) y TS 36.212 (6.4).
//
// No decide qué se manda en cada subtrama (eso sigue en phy_procedures_lte_eNb_NB_IoT.c): arma las señales y los canales
// sobre la rejilla del PRB ancla y la coloca, girada, en la rejilla LTE. Es idéntica bit a bit a la bajada de OAI que
// salió al aire, salvo en un error de OAI que aquí no está (O15 en docs/correcciones.md); lo comprueba
// enb/tests/narrowcast/bajada.py en todas las celdas posibles.
//
// Las tablas se calculan al configurar, en coma flotante sin -ffast-math y sin contraer multiplicaciones y sumas:
// con otro redondeo cambiaría algún bit. Lo que se hace en cada subtrama es aritmética entera, sin memoria dinámica.
#pragma once
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <numbers>
#include <span>
#include "../../comun/convolucional.hpp"
#include "../../comun/secuencias.hpp"
#include "nb_dl.h"

namespace nb::dl {

class bajada {
 public:
  using prb = nb_dl_prb_t;

  bool configurar(const nb_dl_celda_t &c) {
    static constexpr int anchos[] = {6, 15, 25, 50, 75, 100};
    bool ancho = false;
    for (int a : anchos) ancho |= a == c.n_rb;
    if (c.pci < 0 || c.pci > 503 || c.modo < 0 || c.modo > 3 || c.amp < 1 || c.amp > 32767 || !ancho || c.prb < 0 ||
        c.prb >= c.n_rb || (c.n_rb % 2 && c.prb == c.n_rb / 2) || c.fft < 12 * c.n_rb + 2 || c.cp0 < 1 || c.cp < 1 ||
        c.escala < 0 || c.escala > 5)
      return false;
    c_ = c;
    const int mitad = (c.n_rb + 1) / 2, impar = c.n_rb % 2, abajo = c.prb < c.n_rb / 2;
    inicio_ = abajo ? c.fft - 12 * (c.n_rb / 2) - 6 * impar + 12 * (c.prb % mitad) : 1 + 6 * impar + 12 * (c.prb % mitad);
    qpsk_ = int16_t((c.amp * 23170) >> 15);                 // amp/√2 en Q15
    tablas_sincronia();
    tablas_referencia();
    tabla_giro(abajo);
    // Elementos que los datos (NPDCCH y NPDSCH) no usan. Standalone y banda de guarda: NRS. In-band: además la CRS de
    // LTE del puerto 0 (símbolos 4, 7 y 11). v = 3 en los símbolos 4, 6, 11 y 13 (TS 36.211 6.10.1.2 y 10.2.6.2)
    for (int l = 0; l < 14; l++) {
      const bool nrs = l == 5 || l == 6 || l == 12 || l == 13;
      const bool crs = c.modo < 2 && (l == 4 || l == 7 || l == 11);
      const int v = (l == 4 || l == 6 || l == 11 || l == 13) ? 3 : 0;
      for (int k = 0; k < 12; k++) {
        salta_datos_[l][k] = (nrs || crs) && k % 6 == (c.pci % 6 + v) % 6;
        // NPBCH: el UE aún no sabe el modo y supone NRS y CRS de cuatro puertos (10.2.4.4): una de cada tres
        const bool rs = (l >= 4 && l <= 8) || l >= 11;
        salta_npbch_[l][k] = rs && k % 3 == c.pci % 3;
      }
    }
    npbch_e_.fill(0);
    return true;
  }

  // NPSS (10.2.7.1): Zadoff-Chu de longitud 11 y raíz 5 con el código S(l), en los símbolos 3..13; k = 11 vacío
  void npss(prb &g) const {
    for (int l = 0; l < 11; l++)
      for (int k = 0; k < 12; k++) poner(g, 3 + l, k, npss_[l][k]);
  }

  // NSSS (10.2.7.2): d(n), n = 0..131, primero en frecuencia, en los símbolos 3..13
  void nsss(prb &g, int trama) const {
    const auto &d = nsss_[(trama / 2) % 4];
    for (int n = 0; n < 132; n++) poner(g, 3 + n / 12, n % 12, d[size_t(n)]);
  }

  // NRS del puerto 2000 (10.2.6): símbolos 5 y 6 de cada ranura, k = 6m + (v + N_ID mod 6) mod 6
  void nrs(prb &g, int sf) const {
    for (int r = 0; r < 2; r++)
      for (int i = 0; i < 2; i++) {
        const int k0 = ((i ? 3 : 0) + c_.pci % 6) % 6;
        for (int m = 0; m < 2; m++) poner(g, 7 * r + 5 + i, k0 + 6 * m, nrs_[(2 * sf + r) % 20][i][m]);
      }
  }

  // CRS de LTE del puerto 0 (6.10.1) en el PRB ancla: símbolos 0, 4, 7 y 11, o solo el 0
  void crs_lte(prb &g, int sf, bool solo_simbolo0) const {
    static constexpr int simbolo[4] = {0, 4, 7, 11};
    for (int j = 0; j < (solo_simbolo0 ? 1 : 4); j++) {
      const int k0 = ((j % 2 ? 3 : 0) + c_.pci % 6) % 6;
      for (int m = 0; m < 2; m++) poner(g, simbolo[j], k0 + 6 * m, crs_[(2 * sf + j / 2) % 20][j % 2][m]);
    }
  }

  // NPBCH (TS 36.212 6.4.1 y TS 36.211 10.2.4): el MIB se codifica cada 64 tramas en 1600 bits; cada trama manda 200.
  // Sin MIB (nulo) se sigue mandando el último codificado
  void npbch(prb &g, const uint8_t *mib, int trama, bool rel13_5) {
    const int t64 = trama % 64;
    if (t64 == 0 && mib) {
      std::array<uint8_t, 50> c;
      for (int i = 0; i < 34; i++) c[size_t(i)] = (mib[i / 8] >> (7 - i % 8)) & 1;
      const uint32_t r = crc16(std::span<const uint8_t>(c.data(), 34));     // máscara de una antena: 0
      for (int i = 0; i < 16; i++) c[size_t(34 + i)] = (r >> (15 - i)) & 1;
      codificar_cc(c, npbch_e_);
      aleatorizar(npbch_e_.data(), npbch_e_.data(), 1600, uint32_t(c_.pci));
    }
    const uint8_t *x = &npbch_e_[size_t(t64 / 8 * 200)];
    // Rel-13.5: cada elemento se multiplica además por 1, -1, j o -j, con c_init = (N_ID + 1)((n_f mod 8) + 1)³ 2⁹ + N_ID
    const uint32_t f8 = uint32_t(trama % 8 + 1);
    gold s((uint32_t(c_.pci + 1) * f8 * f8 * f8 << 9) + uint32_t(c_.pci));
    for (int l = 3, j = 0; l < 14; l++)
      for (int k = 0; k < 12; k++) {
        if (salta_npbch_[l][k]) continue;
        sumar(g, l, k, x[j], x[j + 1]);
        j += 2;
        if (rel13_5) {
          const uint8_t c0 = s.bit(), c1 = s.bit();
          const int tr = c0 == c1 ? (c0 ? 0 : 32767) : (c0 ? 0 : -32767);
          const int ti = c0 == c1 ? (c0 ? -32767 : 0) : (c0 ? 32767 : 0);
          int16_t *v = g.re[l][k];
          const int a = v[0], b = v[1];
          v[0] = int16_t((a * tr - b * ti) >> 15);
          v[1] = int16_t((b * tr + a * ti) >> 15);
        }
      }
  }

  // NPDSCH (6.4.2 de TS 36.212): CRC24A, código convolucional y adaptación de tasa
  static void codificar_npdsch(std::span<const uint8_t> tb, std::span<uint8_t> e) {
    std::array<uint8_t, CC_MAX_K> c;
    const size_t A = 8 * tb.size();
    if (A + 24 > c.size()) throw std::invalid_argument("bloque NPDSCH demasiado grande");
    for (size_t i = 0; i < A; i++) c[i] = (tb[i / 8] >> (7 - i % 8)) & 1;
    const uint32_t r = crc24a(std::span<const uint8_t>(c.data(), A));
    for (size_t i = 0; i < 24; i++) c[A + i] = (r >> (23 - i)) & 1;
    codificar_cc(std::span<const uint8_t>(c.data(), A + 24), e);
  }

  // NPDCCH (6.4.3 de TS 36.212): CRC16 enmascarado con el RNTI
  static void codificar_dci(std::span<const uint8_t> dci, int bits, uint16_t rnti, std::span<uint8_t> e) {
    std::array<uint8_t, 64> c;
    if (bits < 1 || bits + 16 > int(c.size()) || size_t(bits) > 8 * dci.size()) throw std::invalid_argument("DCI");
    for (int i = 0; i < bits; i++) c[size_t(i)] = (dci[size_t(i / 8)] >> (7 - i % 8)) & 1;
    const uint32_t r = crc16(std::span<const uint8_t>(c.data(), size_t(bits))) ^ rnti;
    for (int i = 0; i < 16; i++) c[size_t(bits + i)] = (r >> (15 - i)) & 1;
    codificar_cc(std::span<const uint8_t>(c.data(), size_t(bits + 16)), e);
  }

  uint32_t cinit_npdsch(int rnti, int trama, int sf, bool sib_rel13_5) const {
    const uint32_t r = uint32_t(rnti) & 0xFFFF, N = uint32_t(c_.pci);
    if (sib_rel13_5) return (r << 15) + (N + 1) * (uint32_t(trama % 61) + 1);
    return (r << 14) + (uint32_t(trama % 2) << 13) + (uint32_t(sf) << 9) + N;
  }
  uint32_t cinit_npdcch(int sf) const { return (uint32_t(sf) << 9) + uint32_t(c_.pci); }

  static void aleatorizar(const uint8_t *e, uint8_t *s, int n, uint32_t c_init) {
    gold g(c_init);
    for (int i = 0; i < n; i += 32) {
      const uint32_t w = g.palabra();
      for (int j = 0; j < 32 && i + j < n; j++) s[i + j] = uint8_t((e[i + j] & 1) ^ ((w >> j) & 1));
    }
  }

  // QPSK (b(2i), b(2i+1)) -> ((1 - 2b(2i)) + j(1 - 2b(2i+1))) amp/√2, primero en frecuencia
  int mapear(prb &g, const uint8_t *bits, int l_inicio, int k0, int k1) const {
    int j = 0;
    for (int l = l_inicio; l < 14; l++)
      for (int k = k0; k < k1; k++)
        if (!salta_datos_[l][k]) {
          sumar(g, l, k, bits[j], bits[j + 1]);
          j += 2;
        }
    return j;
  }

  // Fase de cada símbolo (10.2.8): la portadora NB-IoT está a f_NB del centro de la rejilla LTE y cada prefijo la
  // desfasaría. Después, escala y saturación a 16 bits
  void colocar(const prb &g, int sf, int32_t *lte) const {
    const int primero = (sf & 1) * 14;
    for (int l = 0; l < 14; l++) {
      const int32_t co = giro_[size_t(primero + l)][0], si = giro_[size_t(primero + l)][1];
      int16_t *x = reinterpret_cast<int16_t *>(&lte[l * c_.fft + inicio_]);
      for (int k = 0; k < 12; k++) {
        const int32_t i = g.re[l][k][0], q = g.re[l][k][1];
        x[2 * k] = saturar(((i * co - q * si + 0x4000) >> 15) << c_.escala);
        x[2 * k + 1] = saturar(((i * si + q * co + 0x4000) >> 15) << c_.escala);
      }
    }
  }

  int inicio() const { return inicio_; }

 private:
  using iq = std::array<int16_t, 2>;

  static int16_t saturar(int32_t v) { return int16_t(v > 32767 ? 32767 : v < -32768 ? -32768 : v); }
  static void poner(prb &g, int l, int k, iq v) { g.re[l][k][0] = v[0]; g.re[l][k][1] = v[1]; }
  void sumar(prb &g, int l, int k, uint8_t b0, uint8_t b1) const {
    g.re[l][k][0] = int16_t(g.re[l][k][0] + (b0 == 1 ? -qpsk_ : qpsk_));
    g.re[l][k][1] = int16_t(g.re[l][k][1] + (b1 == 1 ? -qpsk_ : qpsk_));
  }
  // Q15 por defecto, como las tablas que salieron al aire: floor(32767 x)
  iq escalar(double re, double im) const {
    const int a = int(std::floor(32767 * re)), b = int(std::floor(32767 * im));
    return {int16_t((c_.amp * a) >> 15), int16_t((c_.amp * b) >> 15)};
  }

  void tablas_sincronia() {
    static constexpr int S[11] = {1, 1, 1, 1, -1, -1, 1, 1, 1, -1, 1};
    for (int l = 0; l < 11; l++)
      for (int k = 0; k < 12; k++) {
        if (k == 11) { npss_[l][k] = {0, 0}; continue; }
        const double a = -std::numbers::pi * 5 * k * (k + 1) / 11;
        npss_[l][k] = escalar(S[l] * std::cos(a), S[l] * std::sin(a));
      }
    // NSSS: b_q(m) es la fila 0, 31, 63 o 127 de la matriz de Hadamard de orden 128; u = N_ID mod 126 + 3;
    // θ_f = 33/132 (n_f/2 mod 4). Se calcula como producto de las dos exponenciales, igual que las tablas de campo
    static constexpr int fila[4] = {0, 31, 63, 127};
    const int q = c_.pci / 126, u = c_.pci % 126 + 3;
    for (int f = 0; f < 4; f++)
      for (int n = 0; n < 132; n++) {
        const int n1 = n % 131;
        const double b = (std::popcount(unsigned(fila[q] & (n % 128))) % 2) ? -1.0 : 1.0;
        const double y1 = (-2.0 * std::numbers::pi) * (33.0 / 132.0 * f) * n;
        const double y2 = -std::numbers::pi * u * n1 * (n1 + 1) / 131;
        const double ar = b * std::cos(y1), ai = b * std::sin(y1), cr = std::cos(y2), ci = std::sin(y2);
        nsss_[size_t(f)][size_t(n)] = escalar(ar * cr - ai * ci, ar * ci + ai * cr);
      }
  }

  // r(m') = (1 - 2c(2m') + j(1 - 2c(2m'+1)))/√2 con c_init = 2¹⁰(7(n_s+1) + l + 1)(2N_ID + 1) + 2N_ID + N_CP
  iq referencia(uint32_t c_init, int m) const {
    gold g(c_init);
    for (int i = 0; i < 2 * m; i++) g.bit();
    const uint8_t b0 = g.bit(), b1 = g.bit();
    return {int16_t(b0 ? -qpsk_ : qpsk_), int16_t(b1 ? -qpsk_ : qpsk_)};
  }
  void tablas_referencia() {
    const uint32_t N = uint32_t(c_.pci);
    for (uint32_t ns = 0; ns < 20; ns++)
      for (uint32_t i = 0; i < 2; i++) {
        const uint32_t l_nrs = 5 + i, l_crs = 4 * i;
        for (int m = 0; m < 2; m++) {
          // NRS: m' = m + N_RB^max - 1 = m + 109 (10.2.6.1)
          nrs_[ns][i][m] = referencia(((7 * (ns + 1) + l_nrs + 1) * (2 * N + 1) << 10) + 2 * N + 1, 109 + m);
          // CRS: m' = m + N_RB^max - N_RB, con m = 2 n_PRB + {0, 1}
          crs_[ns][i][m] = referencia(((7 * (ns + 1) + l_crs + 1) * (2 * N + 1) << 10) + 2 * N + 1,
                                      110 - c_.n_rb + 2 * c_.prb + m);
        }
      }
  }

  // θ(l) = 2π f_NB T_s Σ_{i ≤ l}(N + N_CP,i), contado desde la subtrama par. f_NB T_s = k_c/N: k_c es la distancia en
  // subportadoras del centro de la rejilla LTE al centro del PRB ancla
  void tabla_giro(bool abajo) {
    const double kc = (abajo ? inicio_ - c_.fft : inicio_) + 5.5;
    long muestras = 0;
    for (int l = 0; l < 28; l++) {
      muestras += c_.fft + (l % 7 == 0 ? c_.cp0 : c_.cp);
      const double theta = 2.0 * std::numbers::pi * std::fmod(kc * double(muestras) / c_.fft, 1.0);
      giro_[size_t(l)] = {int32_t(std::lround(32767.0 * std::cos(theta))), int32_t(std::lround(32767.0 * std::sin(theta)))};
    }
  }

  nb_dl_celda_t c_{};
  int inicio_ = 0;
  int16_t qpsk_ = 0;
  iq npss_[11][12]{};
  std::array<std::array<iq, 132>, 4> nsss_{};
  iq nrs_[20][2][2]{}, crs_[20][2][2]{};
  std::array<std::array<int32_t, 2>, 28> giro_{};
  bool salta_datos_[14][12]{}, salta_npbch_[14][12]{};
  std::array<uint8_t, 1600> npbch_e_{};
};

}  // namespace nb::dl
