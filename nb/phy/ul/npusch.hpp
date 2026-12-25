// nextGeNBIot, núcleo propio: receptor NPUSCH de un tono a 15 kHz, formatos 1 (datos) y 2 (ACK/NACK).
//
// Qué hace distinto del heredado (docs/subida.md):
//  - coma flotante de principio a fin: no depende del nivel de la señal en el convertidor;
//  - estima el desfase de frecuencia con todos los pilotos y lo corrige;
//  - sigue el canal con una ventana que se adapta a lo rápido que cambia, en vez de promediar dos pilotos;
//  - mide el ruido y escala las LLR, que es lo que necesita el decodificador turbo;
//  - suma repeticiones y retransmisiones del mismo bloque antes de decodificar;
//  - si el CRC falla, usa los datos ya casi decididos como pilotos y lo intenta otra vez.
#pragma once
#include <algorithm>
#include <array>
#include <bit>
#include <complex>
#include <numbers>
#include "../../comun/secuencias.hpp"
#include "receptor.hpp"
#include "turbo_dec.hpp"

namespace nb::phy {

// Los 14 símbolos de una subtrama en un tono: correlación con la portadora del tono tras quitar el prefijo cíclico.
class demodulador_tono {
 public:
  demodulador_tono() {
    for (int i = 0; i < 1024; i++) { c_[i] = float(std::cos(2 * std::numbers::pi * i / 1024)); s_[i] = float(std::sin(2 * std::numbers::pi * i / 1024)); }
  }
  // iq: 15 N muestras, con N = 512 (7,68 MS/s) o 128 (1,92). La portadora NB-IoT es continua y está a 241/1024 del ritmo
  // de muestreo (1807,5 kHz) o a 244/1024 (457,5 kHz); el tono, a (2 tono - 11)/2N, empieza en cada símbolo tras su
  // prefijo.
  template <int N>
  void subtrama(const int16_t *iq, int sf, int tono, std::complex<float> *y) const {
    static_assert(N == 512 || N == 128);
    constexpr int PORT = N == 512 ? 241 : 244;
    const int dt = (2 * tono - 11) * (512 / N), p0 = (sf & 1) * 512;      // en los dos, media vuelta por subtrama
    int n = 0;
    for (int l = 0; l < 14; l++) {
      n += (l % 7 ? 36 : 40) * N / 512;
      alignas(32) float w[16];                    // fase de las 8 primeras muestras; avanza de 8 en 8
      for (int i = 0; i < 8; i++) { const int p = (p0 + (n + i) * PORT + i * dt) & 1023; w[i] = c_[p]; w[8 + i] = s_[p]; }
      const int p8 = (8 * (PORT + dt)) & 1023;
      const __m256 gr = _mm256_set1_ps(c_[p8]), gi = _mm256_set1_ps(s_[p8]);
      __m256 cr = _mm256_load_ps(w), ci = _mm256_load_ps(w + 8), ar = _mm256_setzero_ps(), ai = ar;
      for (int m = 0; m < N; m += 8) {
        const __m256i v = _mm256_loadu_si256(reinterpret_cast<const __m256i *>(&iq[2 * (n + m)]));
        const __m256 re = _mm256_cvtepi32_ps(_mm256_srai_epi32(_mm256_slli_epi32(v, 16), 16)), im = _mm256_cvtepi32_ps(_mm256_srai_epi32(v, 16));
        ar = _mm256_add_ps(ar, _mm256_add_ps(_mm256_mul_ps(re, cr), _mm256_mul_ps(im, ci)));       // x · e^{-jθ}
        ai = _mm256_add_ps(ai, _mm256_sub_ps(_mm256_mul_ps(im, cr), _mm256_mul_ps(re, ci)));
        const __m256 t = _mm256_sub_ps(_mm256_mul_ps(cr, gr), _mm256_mul_ps(ci, gi));
        ci = _mm256_add_ps(_mm256_mul_ps(cr, gi), _mm256_mul_ps(ci, gr));
        cr = t;
      }
      constexpr float RAIZ = N == 512 ? 22.627417f : 11.313708f;                                    // √N
      y[l] = {sumar(ar) / RAIZ, sumar(ai) / RAIZ};
      n += N;
    }
  }

 private:
  static float sumar(__m256 v) {
    const __m128 a = _mm_add_ps(_mm256_castps256_ps128(v), _mm256_extractf128_ps(v, 1)), b = _mm_hadd_ps(a, a);
    return _mm_cvtss_f32(_mm_hadd_ps(b, b));
  }
  std::array<float, 1024> c_, s_;
};

class receptor_npusch_nb : public receptor_npusch {
  using cf = std::complex<float>;

 public:
  explicit receptor_npusch_nb(int muestras = 7680) : muestras_(muestras) {
    for (auto &m : medias_) m.suma.reserve(3 * (1000 + 24 + 4));     // que no se reserve memoria en pleno funcionamiento
  }
  std::string nombre() const override { return muestras_ == 1920 ? "nuevo-1920" : "nuevo"; }
  int muestras() const override { return muestras_; }

  void empezar(const concesion &c) override {
    c_ = c;
    recibido_ = false;
    n_ = 0;
    const int nsf = c.formato == 1 ? 8 * c.n_ru : 2;
    y_.assign(size_t(nsf) * 14, 0.f);
    if (c.formato == 1) {
      a_medias &m = medias_[size_t(c.rnti) % medias_.size()];
      if (c.nuevo || m.rnti != c.rnti || m.tbs != c.tbs) {
        m.rnti = c.rnti;
        m.tbs = c.tbs;
        m.suma.assign(size_t(3) * (c.tbs + 24 + 4), 0.f);
      }
    }
    if (c.formato == 2) metrica_ = {0, 0};
    if (c_dmrs_.size() < size_t(2 * nsf * c.rep)) c_dmrs_ = secuencia_gold(35, size_t(2 * nsf * c.rep));
    // giro conocido de cada símbolo (10.1.5): e^{jφ}, con período de 28 símbolos (φ̂ avanza π cada subtrama)
    double fi = 0;
    for (int l = 0; l < 28; l++) {
      if (l) fi += 2 * std::numbers::pi * (2 * c.tono - 11) / 1024. * (512 + (l % 7 ? 36 : 40));   // igual a 1,92 MS/s
      giro_[l] = std::polar(1.f, float(-std::fmod(fi + (l % 2) * std::numbers::pi / (c.qm == 1 ? 2 : 4), 2 * std::numbers::pi)));
    }
  }

  void subtrama(const int16_t *iq, int trama, int sf) override {
    const int nsf = int(y_.size() / 14), i = n_ % nsf, rep = n_ / nsf;
    if (rep >= c_.rep || recibido_) return;
    if (i == 0) { trama_ = trama; sf_ = sf; }
    if (muestras_ == 1920) demod_.subtrama<128>(iq, sf, c_.tono, &y_[size_t(i) * 14]);
    else demod_.subtrama<512>(iq, sf, c_.tono, &y_[size_t(i) * 14]);
    for (int l = 0; l < 14; l++) y_[size_t(i) * 14 + l] *= giro_[(n_ * 14 + l) % 28];
    n_++;
    if (n_ % nsf == 0) procesar(rep);
  }

  bool resultado(std::vector<uint8_t> &bits) override {
    bits = bits_;
    return recibido_;
  }
  float cfo_hz() const { return cfo_; }
  float snr_db() const { return snr_; }

 private:
  static constexpr float R2 = std::numbers::sqrt2_v<float> / 2;
  bool piloto(int l) const { return c_.formato == 1 ? l % 7 == 3 : (l % 7 >= 2 && l % 7 <= 4); }

  // Referencias agrupadas por ranura (0,5 ms): h·peso + ruido y el peso (energía de la referencia)
  struct grupo { cf h = 0; float w = 0; };

  // Frecuencia residual en Hz: máximo de la energía sumada de forma coherente en tramos de «tramo» ranuras, en ±limite
  static float buscar_frecuencia(const std::vector<grupo> &v, int tramo, float limite) {
    const int N = int(v.size());
    tramo = std::min(tramo, N);
    auto energia = [&](float f) {
      const cf paso = std::polar(1.f, -std::numbers::pi_v<float> * f * 1e-3f);                      // 2π f 0,5 ms
      float e = 0;
      for (int i = 0; i < N; i += tramo) {
        cf s = 0, z = 1;
        for (int j = i; j < std::min(N, i + tramo); j++, z *= paso) s += v[j].h * z;
        e += std::norm(s);
      }
      return e;
    };
    const float paso = 500.f / float(tramo);       // 1/4 del ancho del lóbulo
    float mejor = 0, em = energia(0);
    for (float f = paso; f <= limite; f += paso)
      for (float g : {f, -f}) if (const float e = energia(g); e > em) { em = e; mejor = g; }
    for (float d = paso / 2; d > .25f; d /= 2)
      for (float g : {mejor - d, mejor + d}) if (const float e = energia(g); e > em) { em = e; mejor = g; }
    return mejor;
  }

  // Canal en cada símbolo (h_): media ponderada con núcleo gaussiano de las ranuras vecinas, interpolada entre centros
  // de ranura. El ancho se elige prediciendo cada ranura con las demás: ancho si el canal está quieto, estrecho si varía.
  void suavizar(const std::vector<grupo> &v) {
    static constexpr float ANCHOS[] = {3.f, 8.f, 20.f, 60.f, 1e4f};       // en ranuras
    const int R = int(v.size());
    std::vector<float> nucleo(static_cast<size_t>(R));
    std::vector<cf> media(static_cast<size_t>(R)), mejor_media(static_cast<size_t>(R));
    float mejor = 1e30f;
    for (const float a : ANCHOS) {
      const int M = std::min(R - 1, int(2.5f * a));
      for (int d = 0; d <= M; d++) nucleo[d] = std::exp(-.5f * float(d * d) / (a * a));
      float err = 0; int usadas = 0;
      for (int i = 0; i < R; i++) {
        cf s = 0; float w = 1e-12f;
        for (int d = 1; d <= std::min(M, i); d++) { s += nucleo[d] * v[i - d].h; w += nucleo[d] * v[i - d].w; }
        for (int d = 1; d <= std::min(M, R - 1 - i); d++) { s += nucleo[d] * v[i + d].h; w += nucleo[d] * v[i + d].w; }
        if (v[i].w > 0) { err += std::norm(v[i].h / v[i].w - s / w) * v[i].w; usadas++; }
        media[i] = (s + v[i].h) / (w + v[i].w);
      }
      if (usadas && err < mejor * .98f) {
        mejor = err; mejor_media = media;
        float s1 = 0, s2 = 0;                     // varianza del canal estimado, en unidades del ruido
        for (int j = 0; j < R; j++) if (const int d = std::abs(j - R / 2); d <= M) { s1 += nucleo[d] * v[j].w; s2 += nucleo[d] * nucleo[d] * v[j].w; }
        var_h_ = s2 / std::max(s1 * s1, 1e-12f);
      }
      if (a > float(R)) break;
    }
    h_.resize(y_.size());
    for (int l = 0; l < int(h_.size()); l++) {
      const float x = float(l) / 7.f - 3.f / 7.f;                          // en ranuras, respecto al centro de la primera
      const int i = std::clamp(int(std::floor(x)), 0, std::max(0, R - 2));
      const float u = std::clamp(x - float(i), 0.f, 1.f);
      h_[l] = R == 1 ? mejor_media[0] : mejor_media[i] * (1 - u) + mejor_media[i + 1] * u;
    }
  }

  void procesar(int rep) {
    const int N = int(y_.size()), ranura0 = rep * N / 7;
    if (c_.formato == 2) { procesar_ack(ranura0); return; }
    a_medias &mia = medias_[size_t(c_.rnti) % medias_.size()];
    const uint32_t abs = uint32_t(trama_ * 10 + sf_);
    const uint32_t ci = (uint32_t(c_.rnti) << 14) + ((abs / 10 % 2) << 13) + ((abs % 10) << 9) + uint32_t(c_.pci);
    const int qm = c_.qm, G = N / 7 * 6 * qm, K = c_.tbs + 24;
    const auto c = secuencia_gold(ci, size_t(G));
    const auto pos = adaptar_tasa(K, G, (c_.rv + 2 * rep) % 4);

    std::vector<cf> ref(y_.size()), yg(y_);       // piloto esperado en cada símbolo (0 en los de datos); señal corregida
    std::vector<grupo> v(static_cast<size_t>(N / 7));
    for (int l = 0; l < N; l++) if (piloto(l)) { ref[l] = pilote(l, ranura0); v[l / 7] = {y_[l] * std::conj(ref[l]), 1}; }
    cfo_ = 0;
    std::vector<float> llr(static_cast<size_t>(G)), total, app;

    for (int pasada = 0;; pasada++) {
      // 1. frecuencia: la primera vez a ciegas con los pilotos; después, solo un retoque con los datos
      const float df = pasada == 0 ? buscar_frecuencia(v, 32, 600.f) : buscar_frecuencia(v, 64, 40.f);
      cfo_ += df;
      corregir(yg, df);
      for (int r = 0; r < int(v.size()); r++) v[r].h *= std::polar(1.f, -2 * std::numbers::pi_v<float> * vueltas(df, float(r * 7 + 3)));
      // 2. canal y ruido: lo que sobra en los pilotos, corregido por lo que absorbe el propio suavizado
      suavizar(v);
      float err = 0, ps = 0;
      for (int l = 0; l < N; l++) {
        ps += std::norm(h_[l]);
        if (piloto(l)) err += std::norm(yg[l] - h_[l] * ref[l]);
      }
      const float np = float(N) / 7, n0 = std::max(err / np * (1 + 2 / np), 1e-9f);
      snr_ = 10 * std::log10(std::max(ps / float(N) / n0, 1e-6f));
      // Certeza de que hay señal: un canal estimado que no destaca sobre su propio error es ruido, y no debe contar.
      // Importa al combinar: si el UE no oyó una concesión, ese envío no existe y no puede estropear los demás.
      const float fe = std::max(0.f, 1 - 2 * var_h_ * n0 * float(N) / std::max(ps, 1e-9f));
      // 3. LLR, sumadas a las de los envíos anteriores del mismo bloque
      for (int l = 0, k = 0; l < N; l++) {
        if (piloto(l)) continue;
        const cf z = yg[l] * std::conj(h_[l]) * (4 * R2 * fe / n0);
        if (qm == 1) { llr[k] = signo(z.real() + z.imag(), c[k]); k++; }
        else { llr[k] = signo(z.real(), c[k]); llr[k + 1] = signo(z.imag(), c[k + 1]); k += 2; }
      }
      total = mia.suma;
      for (int k = 0; k < G; k++) total[pos[k]] += std::clamp(llr[k], -30.f, 30.f);
      // 4. turbo, si la información que suman las LLR alcanza para los K bits: por debajo no hay código que lo salve
      if (informacion(total) < .95f * float(K)) break;
      const bool ultima = pasada == (K < 512 ? 3 : 2) - 1;       // los bloques largos tienen referencias de sobra
      if (turbo_.decodificar(total, K, ultima ? (K < 1000 ? 8 : 6) : 5, bits_, ultima ? nullptr : &app).crc_ok) {
        bits_.resize(size_t(c_.tbs));
        recibido_ = true;
        mia.rnti = 0;                             // completo: si se repitiera, desde cero
        return;
      }
      if (ultima) break;
      // 5. los datos, pesados por su fiabilidad, hacen de pilotos en la siguiente pasada
      for (auto &g : v) g = {};
      for (int l = 0, k = 0; l < N; l++) {
        auto &g = v[l / 7];
        if (piloto(l)) { g.h += yg[l] * std::conj(ref[l]); g.w += 1; continue; }
        cf x;
        if (qm == 1) { const float b = signo(blando(app[pos[k]]), c[k]); x = {R2 * b, R2 * b}; k++; }
        else { x = {R2 * signo(blando(app[pos[k]]), c[k]), R2 * signo(blando(app[pos[k + 1]]), c[k + 1])}; k += 2; }
        g.h += yg[l] * std::conj(x);
        g.w += std::norm(x);
      }
    }
    mia.suma = total;                             // para la siguiente repetición o retransmisión
  }

  // Información mutua que aportan las LLR, en bits: suma de 1 - H(p), con p la probabilidad de error de cada una
  static float informacion(const std::vector<float> &l) {
    static const auto tabla = [] {
      std::array<float, 129> t{};
      for (int i = 1; i < 129; i++) { const double p = 1 / (1 + std::exp(i / 8.)); t[i] = float(1 + p * std::log2(p) + (1 - p) * std::log2(1 - p)); }
      return t;
    }();
    float s = 0;
    for (float v : l) s += tabla[size_t(std::min(std::abs(v) * 8 + .5f, 128.f))];
    return s;
  }
  static float signo(float v, uint8_t bit) { return bit ? -v : v; }
  static float blando(float l) { return l / (std::abs(l) + 2.f); }        // ≈ tanh(l/2), sin funciones lentas
  // vueltas de una frecuencia de f Hz hasta el centro del símbolo l (en símbolos de 1/14 ms: el error del prefijo es < 1 µs)
  static float vueltas(float f, float l) { return std::remainder(f * l / 14e3f, 1.f); }
  static void corregir(std::vector<cf> &y, float f) {
    const cf paso = std::polar(1.f, -2 * std::numbers::pi_v<float> * f / 14e3f);
    cf z = 1;
    for (size_t l = 0; l < y.size(); l++, z *= paso) {
      if (l % 28 == 0) z = std::polar(1.f, -2 * std::numbers::pi_v<float> * vueltas(f, float(l)));
      y[l] *= z;
    }
  }

  // Formato 2: 16 símbolos BPSK iguales y 12 pilotos en 2 ms. Se comparan las dos hipótesis con toda la señal y cada
  // repetición suma. «recibido» si la energía que explica la mejor destaca sobre el ruido (docs/subida.md).
  void procesar_ack(int ranura0) {
    const int N = int(y_.size());
    const uint32_t abs = uint32_t(trama_ * 10 + sf_);
    const auto c = secuencia_gold((uint32_t(c_.rnti) << 14) + ((abs / 10 % 2) << 13) + ((abs % 10) << 9) + uint32_t(c_.pci), 16);
    float total = 0;
    std::array<float, 2> e{};
    std::array<std::vector<cf>, 2> r{std::vector<cf>(y_), std::vector<cf>(y_)};
    for (int l = 0, k = 0; l < N; l++) {
      total += std::norm(y_[l]);
      if (piloto(l)) { const cf p = std::conj(pilote(l, ranura0)); r[0][l] *= p; r[1][l] *= p; continue; }
      const float s = c[k++] ? -R2 : R2;
      r[0][l] *= cf(s, -s);
      r[1][l] *= cf(-s, s);
    }
    for (int ack = 0; ack < 2; ack++) {
      for (float f = -600; f <= 600; f += 100) {  // 2 ms: el lóbulo mide ±500 Hz
        const cf paso = std::polar(1.f, -2 * std::numbers::pi_v<float> * f / 14e3f);
        cf s = 0, z = 1;
        for (int l = 0; l < N; l++, z *= paso) s += r[ack][l] * z;
        if (const float x = std::norm(s) / float(N); x > e[ack]) { e[ack] = x; if (x > e[1 - ack]) cfo_ = f; }
      }
    }
    const float n0 = std::max((total - std::max(e[0], e[1])) / float(N - 1), 1e-9f);
    for (int a = 0; a < 2; a++) metrica_[a] += e[a] / n0;
    const int ack = metrica_[1] > metrica_[0];
    snr_ = 10 * std::log10(std::max((metrica_[ack] - 1) / float(N), 1e-6f));
    bits_ = {uint8_t(ack)};
    if (n_ == 2 * c_.rep) recibido_ = metrica_[ack] > UMBRAL_ACK * std::sqrt(float(c_.rep));
  }
  static constexpr float UMBRAL_ACK = 12.f;

  cf pilote(int l, int ranura0) const {
    const int s = ranura0 + l / 7;
    const float v = (c_dmrs_[s] ? -R2 : R2) * float(std::popcount(unsigned((c_.pci % 16) & (s % 16))) & 1 ? -1 : 1);
    cf r(v, v);
    if (c_.formato == 2) {                        // w̄(m), elegida por la celda y la ranura (10.1.4.1.1)
      const int ns = (2 * (trama_ * 10 + sf_) + l / 7) % 20;
      const auto cc = secuencia_gold(uint32_t(c_.pci), size_t(8 * ns + 8));
      int suma = 0;
      for (int i = 0; i < 8; i++) suma += cc[8 * ns + i] << i;
      r *= std::polar(1.f, 2 * std::numbers::pi_v<float> / 3 * float((suma % 3) * (l % 7 - 2) % 3));
    }
    return r;
  }

  // Lo que lleva sumado cada módem de su bloque a medias: entre dos envíos del mismo bloque se oye a los demás (O48). Los RNTI
  // del MAC son 64 seguidos: a cada uno le toca su sitio
  struct a_medias { int rnti = 0, tbs = 0; std::vector<float> suma; };
  std::array<a_medias, 64> medias_;

  int muestras_;
  concesion c_;
  demodulador_tono demod_;
  decodificador_turbo turbo_;
  std::array<cf, 28> giro_{};
  std::vector<uint8_t> c_dmrs_, bits_;
  std::vector<cf> y_, h_;
  std::array<float, 2> metrica_{};
  int n_ = 0, trama_ = 0, sf_ = 0;
  bool recibido_ = false;
  float cfo_ = 0, snr_ = 0, var_h_ = 0;
};

}  // namespace nb::phy
