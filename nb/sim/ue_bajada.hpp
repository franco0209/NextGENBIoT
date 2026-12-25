// nextGeNBIot: receptor de bajada de un UE simulado (docs/ue-simulado.md). Demodula el PRB ancla de lo que transmite
// el eNB y decodifica NPDCCH y NPDSCH (TS 36.211 10.2 y TS 36.212 6.4). La señal sale directamente de la radio falsa,
// sin ruido ni canal. Escrito desde la especificación; de la bajada del eNB solo reutiliza primitivas ya probadas
// (secuencia de Gold, CRC y el codificador convolucional, que aquí sirve para exigir que lo decodificado sea
// exactamente lo recibido: sin ese control, con CRC de 16 bits aparecerían DCI que nadie mandó).
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <cstdint>
#include <deque>
#include <numbers>
#include <optional>
#include <set>
#include <span>
#include <vector>
#include "../comun/convolucional.hpp"
#include "../comun/secuencias.hpp"

namespace nb::sim {

using cf = std::complex<float>;

// Dónde está el PRB ancla en la rejilla que el eNB modula (25 PRB a 7,68 MS/s o 6 PRB a 1,92)
struct celda_dl {
  int pci = 0, fft = 512, cp0 = 40, cp = 36, inicio = 115;
  double kc = 120.5;   // centro del PRB ancla respecto al centro de la rejilla LTE, en subportadoras
  int muestras() const { return 15 * fft; }
  static celda_dl de(int n_rb, int prb, int pci) {
    celda_dl c;
    c.pci = pci;
    c.fft = n_rb == 6 ? 128 : n_rb == 15 ? 256 : 512;
    c.cp0 = c.fft * 160 / 2048;
    c.cp = c.fft * 144 / 2048;
    const int mitad = (n_rb + 1) / 2, impar = n_rb % 2;
    const bool abajo = prb < n_rb / 2;
    c.inicio = abajo ? c.fft - 12 * (n_rb / 2) - 6 * impar + 12 * (prb % mitad) : 1 + 6 * impar + 12 * (prb % mitad);
    c.kc = (abajo ? c.inicio - c.fft : c.inicio) + 5.5;
    return c;
  }
};

using rejilla = std::array<std::array<cf, 12>, 14>;   // [símbolo][subportadora] de una subtrama

class demodulador {
 public:
  explicit demodulador(const celda_dl &c) : c_(c), tw_(size_t(c.fft)) {
    for (int m = 0; m < c.fft; m++) tw_[size_t(m)] = std::polar(1.0f, float(-2 * std::numbers::pi * m / c.fft));
    long muestras = 0;   // 10.2.8: θ(l) = 2π f_NB T_s Σ_{i ≤ l}(N + N_CP,i), contado desde la subtrama par
    for (int l = 0; l < 28; l++) {
      muestras += c.fft + (l % 7 == 0 ? c.cp0 : c.cp);
      const double th = 2 * std::numbers::pi * std::fmod(c.kc * double(muestras) / c.fft, 1.0);
      derotar_[size_t(l)] = std::polar(1.0f, float(-th));
    }
  }

  // iq: las muestras() muestras I/Q de una subtrama; sf: su número dentro de la trama
  rejilla operator()(const int16_t *iq, int sf) const {
    rejilla g;
    int pos = 0;
    for (int l = 0; l < 14; l++) {
      pos += l % 7 == 0 ? c_.cp0 : c_.cp;
      for (int k = 0; k < 12; k++) {
        const int f = c_.inicio + k;
        std::complex<float> s = 0;
        for (int n = 0, i = 0; n < c_.fft; n++, i = (i + f) & (c_.fft - 1))
          s += std::complex<float>(iq[2 * (pos + n)], iq[2 * (pos + n) + 1]) * tw_[size_t(i)];
        g[size_t(l)][size_t(k)] = s * derotar_[size_t((sf & 1) * 14 + l)] / float(c_.fft);
      }
      pos += c_.fft;
    }
    return g;
  }
  const celda_dl &celda() const { return c_; }

 private:
  celda_dl c_;
  std::vector<cf> tw_;
  std::array<cf, 28> derotar_{};
};

// Elementos del PRB que llevan NRS (puerto 2000): símbolos 5 y 6 de cada ranura, k = 6m + (v + N_ID mod 6) mod 6
inline bool es_nrs(int l, int k, int pci) {
  const int s = l % 7;
  return (s == 5 || s == 6) && k % 6 == (pci % 6 + (s == 6 ? 3 : 0)) % 6;
}

// Canal (una sola ganancia compleja: no hay dispersión) estimado con las NRS de la subtrama (10.2.6.1)
inline cf estimar_canal(const rejilla &g, int pci, int sf) {
  cf suma = 0;
  for (int ranura = 0; ranura < 2; ranura++)
    for (int i = 0; i < 2; i++) {
      const uint32_t ns = uint32_t(2 * sf + ranura), l = uint32_t(5 + i);
      gold sec(((7 * (ns + 1) + l + 1) * (2 * uint32_t(pci) + 1) << 10) + 2 * uint32_t(pci) + 1);
      for (int j = 0; j < 2 * 109; j++) sec.bit();   // m' = m + N_RB^max - 1
      for (int m = 0; m < 2; m++) {
        const float re = sec.bit() ? -1.f : 1.f, im = sec.bit() ? -1.f : 1.f;
        const int k = ((i ? 3 : 0) + pci % 6) % 6 + 6 * m;
        suma += g[size_t(7 * ranura + 5 + i)][size_t(k)] * std::conj(cf(re, im) * float(std::numbers::sqrt2 / 2));
      }
    }
  return suma / 8.f;
}

inline constexpr int G_PRB = 320;   // bits de datos por subtrama en standalone y banda de guarda
using llr_subtrama = std::array<float, G_PRB>;

// Valores blandos (positivo = bit 0) de los datos de la subtrama. energia: potencia media de los elementos de datos
// respecto a la de las NRS (cerca de 1 si hay datos, cerca de 0 si la subtrama va vacía)
inline llr_subtrama llr_datos(const rejilla &g, cf h, int pci, float &energia) {
  llr_subtrama x{};
  energia = 0;
  const float n = std::norm(h);
  if (n < 1e-12f) return x;
  int j = 0;
  for (int l = 0; l < 14; l++)
    for (int k = 0; k < 12; k++) {
      if (es_nrs(l, k, pci)) continue;
      const cf z = g[size_t(l)][size_t(k)] * std::conj(h) / n;
      x[size_t(j++)] = z.real() * std::numbers::sqrt2_v<float>;
      x[size_t(j++)] = z.imag() * std::numbers::sqrt2_v<float>;
      energia += std::norm(z);
    }
  energia /= float(j / 2);
  return x;
}

// Posición en d(0..3K-1) (d_i(k) en i K + k) de cada uno de los E bits tras la adaptación de tasa (TS 36.212 5.1.4.2)
inline std::vector<int> mapa_cc(int K, int E) {
  static constexpr int P[32] = {1, 17, 9, 25, 5, 21, 13, 29, 3, 19, 11, 27, 7, 23, 15, 31,
                                0, 16, 8, 24, 4, 20, 12, 28, 2, 18, 10, 26, 6, 22, 14, 30};
  const int R = (K + 31) / 32, KP = 32 * R, ND = KP - K;
  std::vector<int> w;
  for (int i = 0; i < 3; i++)
    for (int k = 0; k < KP; k++) {
      const int y = P[k / R] + 32 * (k % R);
      w.push_back(y < ND ? -1 : i * K + y - ND);
    }
  std::vector<int> mapa;
  mapa.reserve(size_t(E));
  for (size_t j = 0; int(mapa.size()) < E; j = (j + 1) % w.size())
    if (w[j] >= 0) mapa.push_back(w[j]);
  return mapa;
}

// Viterbi del código convolucional de cola circular (5.1.3.1): da tres vueltas y se queda con la del centro
inline std::vector<uint8_t> viterbi_cc(std::span<const float> d, int K) {
  static constexpr unsigned G[3] = {0133, 0171, 0165};
  std::array<std::array<uint8_t, 2>, 64> salida{};
  for (unsigned s = 0; s < 64; s++)
    for (unsigned u = 0; u < 2; u++) {
      const unsigned r = s | (u << 6);
      for (int i = 0; i < 3; i++) salida[s][u] |= uint8_t((std::popcount(r & G[i]) & 1) << i);
    }
  const int T = 3 * K;
  std::vector<uint8_t> elegido(size_t(T) * 64);
  std::array<float, 64> m{}, n{};
  for (int t = 0; t < T; t++) {
    const int k = t % K;
    const float a = d[size_t(k)], b = d[size_t(K + k)], c = d[size_t(2 * K + k)];
    float rama[8];
    for (int o = 0; o < 8; o++) rama[o] = (o & 1 ? -a : a) + (o & 2 ? -b : b) + (o & 4 ? -c : c);
    float mejor = -1e30f;
    for (unsigned s2 = 0; s2 < 64; s2++) {   // estado siguiente: (s >> 1) | (u << 5)
      const unsigned u = s2 >> 5, s0 = (s2 & 31) << 1;
      const float x0 = m[s0] + rama[salida[s0][u]], x1 = m[s0 | 1] + rama[salida[s0 | 1][u]];
      elegido[size_t(t) * 64 + s2] = x1 > x0;
      n[s2] = std::max(x0, x1);
      mejor = std::max(mejor, n[s2]);
    }
    for (unsigned s = 0; s < 64; s++) m[s] = n[s] - mejor;
  }
  unsigned s = unsigned(std::max_element(m.begin(), m.end()) - m.begin());
  std::vector<uint8_t> bits(static_cast<size_t>(K));
  for (int t = T - 1; t >= 0; t--) {
    if (t >= K && t < 2 * K) bits[size_t(t - K)] = uint8_t(s >> 5);
    s = ((s & 31) << 1) | elegido[size_t(t) * 64 + s];
  }
  return bits;
}

// Decodifica E valores blandos en K bits y devuelve cuántos de los E signos no concuerdan al recodificar
inline std::vector<uint8_t> decodificar_cc(std::span<const float> e, int K, int &discrepancias) {
  const std::vector<int> mapa = mapa_cc(K, int(e.size()));
  std::vector<float> d(size_t(3 * K), 0.f);
  for (size_t j = 0; j < e.size(); j++) d[size_t(mapa[j])] += e[j];
  std::vector<uint8_t> bits = viterbi_cc(d, K);
  std::vector<uint8_t> re(e.size());
  codificar_cc(bits, re);
  discrepancias = 0;
  for (size_t j = 0; j < e.size(); j++) discrepancias += re[j] != uint8_t(e[j] < 0);
  return bits;
}

struct dci_recibida {
  uint16_t rnti = 0;
  uint32_t bits = 0;   // los 23 bits de la DCI, el primero en el bit 22
  int sf_init = 0;     // subtrama con la que se inicializó la aleatorización
  bool operator==(const dci_recibida &o) const { return rnti == o.rnti && bits == o.bits; }
};

// NPDCCH de agregación 2 (todo el PRB). No se sabe dónde empezó el grupo de 4 subtramas que comparte aleatorización
// (10.2.5.2), así que se prueban los diez valores posibles de la subtrama inicial
inline std::optional<dci_recibida> decodificar_npdcch(const llr_subtrama &x, int pci) {
  constexpr int A = 23, K = A + 16;
  for (int sf = 0; sf < 10; sf++) {
    gold sec((uint32_t(sf) << 9) + uint32_t(pci));
    llr_subtrama e;
    for (int j = 0; j < G_PRB; j++) e[size_t(j)] = sec.bit() ? -x[size_t(j)] : x[size_t(j)];
    int mal = 0;
    const std::vector<uint8_t> b = decodificar_cc(e, K, mal);
    if (mal > 3) continue;
    dci_recibida r;
    r.sf_init = sf;
    for (int i = 0; i < A; i++) r.bits = (r.bits << 1) | b[size_t(i)];
    uint32_t crc = 0;
    for (int i = A; i < K; i++) crc = (crc << 1) | b[size_t(i)];
    r.rnti = uint16_t(crc ^ crc16(std::span<const uint8_t>(b.data(), A)));
    return r;
  }
  return std::nullopt;
}

// Bloque de transporte en NPDSCH: sfs son las n_sf * n_rep subtramas en el orden en que se transmiten (cada subtrama
// del bloque se repite min(n_rep, 4) veces seguidas y, con n_rep > 4, el ciclo vuelve a empezar; 10.2.3). primera(c) da
// la subtrama absoluta donde empieza el ciclo c, para la aleatorización. Devuelve los bytes si el CRC es correcto
struct subtrama_dl {
  long abs = 0;
  llr_subtrama llr{};
};
inline std::optional<std::vector<uint8_t>> decodificar_npdsch(std::span<const subtrama_dl> sfs, int n_sf, int n_rep,
                                                              int tbs, uint16_t rnti, bool sib_rel13_5, int pci) {
  if (int(sfs.size()) != n_sf * n_rep || tbs < 8 || tbs % 8) return std::nullopt;
  const int E = n_sf * G_PRB;
  std::vector<float> acc(size_t(E), 0.f);
  size_t i_sf = 0;
  for (int hechas = 0; hechas < n_rep; hechas += 4) {
    const int reps = std::min(4, n_rep - hechas);
    const long abs = sfs[i_sf].abs;
    const int trama = int(abs / 10 % 1024), sf = int(abs % 10);
    const uint32_t c_init = sib_rel13_5 ? (uint32_t(rnti) << 15) + uint32_t(pci + 1) * uint32_t(trama % 61 + 1)
                                        : (uint32_t(rnti) << 14) + (uint32_t(trama % 2) << 13) + (uint32_t(sf) << 9) + uint32_t(pci);
    gold sec(c_init);
    std::vector<uint8_t> c(static_cast<size_t>(E));
    for (auto &v : c) v = sec.bit();
    for (int i = 0; i < n_sf; i++)
      for (int r = 0; r < reps; r++, i_sf++)
        for (int j = 0; j < G_PRB; j++) {
          const int p = i * G_PRB + j;
          acc[size_t(p)] += c[size_t(p)] ? -sfs[i_sf].llr[size_t(j)] : sfs[i_sf].llr[size_t(j)];
        }
  }
  const int A = tbs, K = A + 24;
  int mal = 0;
  const std::vector<uint8_t> b = decodificar_cc(acc, K, mal);
  uint32_t crc = 0;
  for (int i = A; i < K; i++) crc = (crc << 1) | b[size_t(i)];
  if (crc != crc24a(std::span<const uint8_t>(b.data(), size_t(A))) || mal > E / 50) return std::nullopt;
  std::vector<uint8_t> tb(size_t(A / 8), 0);
  for (int i = 0; i < A; i++) tb[size_t(i / 8)] |= uint8_t(b[size_t(i)] << (7 - i % 8));
  return tb;
}

// Correlación normalizada de la subtrama con la NPSS (10.2.7.1): 1 si es la subtrama 5 y la temporización es exacta
inline double correlacion_npss(const rejilla &g) {
  static constexpr int S[11] = {1, 1, 1, 1, -1, -1, 1, 1, 1, -1, 1};
  std::complex<double> s = 0;
  double p = 0, q = 0;
  for (int l = 0; l < 11; l++)
    for (int k = 0; k < 11; k++) {
      const std::complex<double> r = double(S[l]) * std::polar(1.0, -std::numbers::pi * 5 * k * (k + 1) / 11);
      const std::complex<double> y = g[size_t(3 + l)][size_t(k)];
      s += y * std::conj(r);
      p += std::norm(y);
      q += std::norm(r);
    }
  return p > 0 ? std::abs(s) / std::sqrt(p * q) : 0;
}

// R del NPDCCH: campo «número de repeticiones de la DCI» y R_max del espacio de búsqueda (TS 36.213 16.6)
inline int r_de_dci(int campo, int rmax) {
  if (rmax >= 8) return (rmax / 8) << campo;
  return std::min(1 << campo, rmax);
}

// Lo mismo donde se buscan los avisos (espacio Type1, tabla 16.6-2), con los 3 bits de la DCI N2. 0: valor no usado
inline int r_de_aviso(int campo, int rmax) {
  static constexpr int T[4][8] = {{1, 4, 8, 16, 32, 64, 128, 256}, {1, 4, 16, 32, 64, 128, 256, 512},
                                  {1, 8, 32, 64, 128, 256, 512, 1024}, {1, 8, 64, 128, 256, 512, 1024, 2048}};
  if (rmax > 128) return T[rmax / 512 - (rmax == 2048)][campo];
  return 1 << campo <= rmax ? 1 << campo : 0;
}

// SIB1-NB (16.4.1.3): subtrama 4 de tramas alternas durante 16 tramas, 4, 8 o 16 veces cada 256
inline bool es_sib1(long abs, int pci, int info) {
  const int rep = info % 3 == 0 ? 4 : info % 3 == 1 ? 8 : 16, periodo = 256 / rep;
  const int inicio = rep == 4 ? 16 * (pci % 4) : rep == 8 ? 16 * (pci % 2) : pci % 2;
  const int t = int(abs / 10 % 1024) % periodo;
  return abs % 10 == 4 && t >= inicio && t < inicio + 16 && (t - inicio) % 2 == 0;
}

// Sigue la bajada subtrama a subtrama: localiza las DCI (con sus repeticiones) y recibe los NPDSCH que se le pidan.
// No conoce de antemano dónde van los SI: los encuentra decodificándolos cuando un NPDSCH no cuadra.
class receptor_bajada {
 public:
  struct dci_completa {
    dci_recibida dci;
    long inicio = 0, fin = 0;
    int r = 1;
  };
  struct bloque {
    bool ok = false;
    std::vector<uint8_t> tb;
    long inicio = 0, fin = 0;
    uint16_t rnti = 0;
    int si_excluidas = 0;   // subtramas de SI que hubo que saltar
  };

  receptor_bajada(const celda_dl &c, int sib1_info, int si_tbs, int si_nsf)
      : demod_(c), sib1_info_(sib1_info), si_tbs_(si_tbs), si_nsf_(si_nsf) {}

  // Subtrama NB-IoT para el UE: ni NPBCH, NPSS, NSSS ni SIB1 (las de SI se descubren después)
  bool es_nb(long abs) const {
    const int sf = int(abs % 10), trama = int(abs / 10 % 1024);
    return sf != 0 && sf != 5 && !(sf == 9 && trama % 2 == 0) && !es_sib1(abs, demod_.celda().pci, sib1_info_);
  }

  // Procesa la subtrama abs (consecutivas). rmax(rnti) da el R_max del espacio de búsqueda en que se espera ese RNTI, o
  // 0 si ese RNTI no interesa. Devuelve las DCI que terminan en esta subtrama.
  template <class F>
  std::vector<dci_completa> subtrama(long abs, const int16_t *iq, F &&rmax) {
    std::vector<dci_completa> out;
    registro r;
    r.abs = abs;
    r.nb = es_nb(abs);
    if (r.nb) {
      const rejilla g = demod_(iq, int(abs % 10));
      const cf h = estimar_canal(g, demod_.celda().pci, int(abs % 10));
      r.llr = llr_datos(g, h, demod_.celda().pci, r.energia);
    }
    historia_.push_back(r);
    while (historia_.size() > 2048) historia_.pop_front();
    if (!r.nb || r.energia < 0.25f) return out;

    const auto d = decodificar_npdcch(r.llr, demod_.celda().pci);
    if (seguida_.r && d && *d == seguida_.dci) {
      seguida_.fin = abs;
      if (++vistas_ == seguida_.r) {
        out.push_back(seguida_);
        seguida_.r = 0;
      }
    } else if (d) {
      if (seguida_.r) incompletas_++;
      seguida_.r = 0;
      const int rm = rmax(d->rnti);
      dci_completa c;
      c.dci = *d;
      c.inicio = c.fin = abs;
      c.r = rm ? r_de_dci(int(d->bits & 3), rm) : 1;
      if (c.r <= 1) out.push_back(c);
      else { seguida_ = c; vistas_ = 1; }
    }
    if (seguida_.r && abs - seguida_.inicio > 4 * seguida_.r + 64) {
      incompletas_++;
      seguida_.r = 0;
    }
    return out;
  }

  int dci_incompletas() const { return incompletas_; }

  // Empieza en la primera subtrama NB-IoT que quede tras saltar k0 a partir de fin_dci + 5 (16.4.1)
  void esperar(uint16_t rnti, long fin_dci, int k0, int n_sf, int n_rep, int tbs) {
    espera_ = {true, rnti, fin_dci + 5, k0, n_sf, n_rep, tbs};
  }
  bool esperando() const { return espera_.activa; }
  void cancelar() { espera_.activa = false; }

  // Llamar tras cada subtrama. Devuelve el bloque cuando lo tiene entero (ok) o cuando se rinde (!ok)
  std::optional<bloque> npdsch() {
    if (!espera_.activa || historia_.empty()) return std::nullopt;
    const long ultima = historia_.back().abs;
    std::vector<subtrama_dl> sfs;
    int si = 0;
    if (!reunir(sfs, si)) {
      if (ultima - espera_.desde > 20L * espera_.n_sf * espera_.n_rep + 200) return rendirse(ultima);
      return std::nullopt;
    }
    auto tb = decodificar_npdsch(sfs, espera_.n_sf, espera_.n_rep, espera_.tbs, espera_.rnti, false, demod_.celda().pci);
    if (!tb) {
      // puede que una de las subtramas fuera de SI: se buscan y se vuelve a intentar
      buscar_si(espera_.desde - 3 * si_nsf_, ultima);
      std::vector<subtrama_dl> otra;
      int si2 = 0;
      if (reunir(otra, si2) && si2 != si) {
        tb = decodificar_npdsch(otra, espera_.n_sf, espera_.n_rep, espera_.tbs, espera_.rnti, false, demod_.celda().pci);
        if (tb) {
          sfs = std::move(otra);
          si = si2;
        }
      }
      if (!tb) {
        if (ultima - sfs.back().abs >= 11) return rendirse(ultima);   // aún da tiempo a contestar (k0 >= 13)
        return std::nullopt;
      }
    }
    bloque b;
    b.ok = true;
    b.tb = std::move(*tb);
    b.inicio = sfs.front().abs;
    b.fin = sfs.back().abs;
    b.rnti = espera_.rnti;
    b.si_excluidas = si;
    espera_.activa = false;
    return b;
  }

  // Subtramas NB-IoT (sin las de SI conocidas) en [desde, hasta)
  int nb_entre(long desde, long hasta) const {
    int n = 0;
    for (long t = desde; t < hasta; t++) n += es_nb(t) && !si_.count(t);
    return n;
  }

 private:
  struct registro {
    long abs = 0;
    bool nb = false;
    float energia = 0;
    llr_subtrama llr{};
  };
  struct pedido {
    bool activa = false;
    uint16_t rnti = 0;
    long desde = 0;
    int k0 = 0, n_sf = 0, n_rep = 0, tbs = 0;
  };

  const registro *en(long abs) const {
    if (historia_.empty()) return nullptr;
    const long i = abs - historia_.front().abs;
    return i >= 0 && i < long(historia_.size()) ? &historia_[size_t(i)] : nullptr;
  }

  bool reunir(std::vector<subtrama_dl> &sfs, int &si) const {
    const int total = espera_.n_sf * espera_.n_rep;
    int saltar = espera_.k0;
    si = 0;
    for (long t = espera_.desde; const registro *r = en(t); t++) {
      if (!r->nb) continue;
      if (si_.count(t)) { si++; continue; }
      if (saltar > 0) { saltar--; continue; }
      sfs.push_back({t, r->llr});
      if (int(sfs.size()) == total) return true;
    }
    return false;
  }

  void buscar_si(long desde, long hasta) {
    for (long t = desde; t <= hasta; t++) {
      const registro *r = en(t);
      if (!r || !r->nb || r->energia < 0.25f || si_.count(t) || probadas_.count(t)) continue;
      std::vector<subtrama_dl> sfs;
      for (long u = t; int(sfs.size()) < si_nsf_; u++) {
        const registro *q = en(u);
        if (!q) break;
        if (q->nb) sfs.push_back({u, q->llr});
      }
      if (int(sfs.size()) < si_nsf_) continue;
      probadas_.insert(t);
      if (decodificar_npdsch(sfs, si_nsf_, 1, si_tbs_, 0xFFFF, true, demod_.celda().pci))
        for (const auto &s : sfs) si_.insert(s.abs);
    }
  }

  std::optional<bloque> rendirse(long ultima) {
    bloque b;
    b.ok = false;
    b.inicio = espera_.desde;
    b.fin = ultima;
    b.rnti = espera_.rnti;
    espera_.activa = false;
    return b;
  }

  demodulador demod_;
  int sib1_info_, si_tbs_, si_nsf_;
  std::deque<registro> historia_;
  std::set<long> si_, probadas_;
  dci_completa seguida_{{}, 0, 0, 0};
  int vistas_ = 0, incompletas_ = 0;
  pedido espera_;
};

}  // namespace nb::sim
