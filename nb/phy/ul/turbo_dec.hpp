// nextGeNBIot, núcleo propio: decodificador turbo de LTE/NB-IoT en coma flotante (AVX2).
// BCJR con las colas, sobre el trellis completo en los bloques cortos y en cuatro ventanas en los largos, y máx* con corrección lineal, a una décima de dB del
// log-MAP exacto si las LLR están bien escaladas. Convenio: LLR > 0 significa bit 0.
#pragma once
#include <immintrin.h>
#include <array>
#include <cmath>
#include <span>
#include <vector>
#include "../../comun/secuencias.hpp"
#include "../../comun/turbo.hpp"

namespace nb::phy {

class decodificador_turbo {
 public:
  struct resultado { bool crc_ok = false; int iteraciones = 0; };

  // d: LLR de d(0), d(1), d(2) seguidas, K+4 cada una, como salen de adaptar_tasa. bits: K bits decididos (incluye CRC).
  // app, si no es nulo, recibe las LLR a posteriori de los 3(K+4) bits codificados (para reestimar el canal).
  resultado decodificar(std::span<const float> d, int K, int iter_max, std::vector<uint8_t> &bits, std::vector<float> *app = nullptr) {
    const int D = K + 4;
    if (K != K_) { K_ = K; pi_ = entrelazador_qpp(K); }
    for (auto *v : {&xs_, &z1_, &z2_, &xp_, &le1_, &le2_, &la_, &ap1_, &ap2_, &l_}) v->assign(size_t(K) + 8, 0.f);
    for (int k = 0; k < K; k++) { xs_[k] = d[k]; z1_[k] = d[D + k]; z2_[k] = d[2 * D + k]; }
    // colas, en el orden de 5.1.3.2.2: {x_K, z_K, x_K+1, z_K+1, x_K+2, z_K+2, x'_K, z'_K, ...}
    float cola[12];
    for (int i = 0; i < 4; i++) { cola[3 * i] = d[K + i]; cola[3 * i + 1] = d[D + K + i]; cola[3 * i + 2] = d[2 * D + K + i]; }
    for (int i = 0; i < 3; i++) { z1_[K + i] = cola[2 * i + 1]; z2_[K + i] = cola[7 + 2 * i]; }
    for (int k = 0; k < K; k++) xp_[k] = xs_[pi_[k]];

    resultado r;
    bits.resize(K);
    for (auto &c : borde_a_) for (auto &v : c) v = {};
    for (auto &c : borde_b_) for (auto &v : c) v = {};
    std::vector<float> &x = l_;
    for (int it = 0; it < iter_max; it++) {
      for (int k = 0; k < K; k++) x[k] = xs_[k] + le2_[k];
      for (int i = 0; i < 3; i++) x[K + i] = cola[2 * i];
      pasar<false>(x.data(), z1_.data(), K, 0, le1_.data(), nullptr); // le1 = a posteriori - entrada
      for (int k = 0; k < K; k++) x[k] = xp_[k] + le1_[pi_[k]];
      for (int i = 0; i < 3; i++) x[K + i] = cola[6 + 2 * i];
      pasar<false>(x.data(), z2_.data(), K, 1, la_.data(), nullptr);
      for (int k = 0; k < K; k++) {
        le2_[pi_[k]] = la_[k];
        bits[pi_[k]] = x[k] + la_[k] < 0;
      }
      r.iteraciones = it + 1;
      uint32_t crc = 0;
      for (int i = 0; i < 24; i++) crc = (crc << 1) | bits[K - 24 + i];
      if (crc == crc24a(std::span<const uint8_t>(bits.data(), size_t(K) - 24))) {
        // un bloque de ceros también cumple el CRC: es lo que sale si no hay señal
        for (uint8_t b : bits) if (b) { r.crc_ok = true; break; }
        break;
      }
    }
    if (app) {                                     // una pasada más para la paridad de los dos codificadores
      for (int k = 0; k < K; k++) x[k] = xs_[k] + le2_[k];
      for (int i = 0; i < 3; i++) x[K + i] = cola[2 * i];
      pasar<true>(x.data(), z1_.data(), K, 0, la_.data(), ap1_.data());
      for (int k = 0; k < K; k++) x[k] = xp_[k] + le1_[pi_[k]];
      for (int i = 0; i < 3; i++) x[K + i] = cola[6 + 2 * i];
      pasar<true>(x.data(), z2_.data(), K, 1, la_.data(), ap2_.data());
      app->assign(size_t(3) * D, 0.f);
      for (int k = 0; k < K; k++) { (*app)[k] = xs_[k] + le1_[k] + le2_[k]; (*app)[D + k] = ap1_[k]; (*app)[2 * D + k] = ap2_[k]; }
      for (int i = 0; i < 4; i++) for (int j = 0; j < 3; j++) (*app)[size_t(j) * D + K + i] = d[j * D + K + i];
    }
    return r;
  }

 private:
  struct trellis {
    alignas(32) int sig[2][8];                    // estado siguiente con entrada u
    alignas(32) int ant[2][8];                    // estado anterior: las dos ramas que llegan a cada estado
    alignas(32) float au[2][8], az[2][8];         // signos de u y z de esas ramas (+1/2 = bit 0)
    alignas(32) float dz[2][8];                   // signo de z al salir de cada estado con entrada u
    trellis() {
      int llegan[8] = {};
      for (int s = 0; s < 8; s++)
        for (int u = 0; u < 2; u++) {
          const int s1 = s >> 2, s2 = (s >> 1) & 1, s3 = s & 1, a = u ^ s2 ^ s3, z = a ^ s1 ^ s3, n = (a << 2) | (s1 << 1) | s2;
          sig[u][s] = n;
          dz[u][s] = z ? -.5f : .5f;
          const int j = llegan[n]++;
          ant[j][n] = s; au[j][n] = u ? -.5f : .5f; az[j][n] = z ? -.5f : .5f;
        }
    }
  };
  static __m256 maxs(__m256 a, __m256 b) {        // máx*: max(a,b) + max(0, ln2 - |a-b|/4)
    const __m256 dif = _mm256_andnot_ps(_mm256_set1_ps(-0.f), _mm256_sub_ps(a, b));
    const __m256 c = _mm256_sub_ps(_mm256_set1_ps(0.6931f), _mm256_mul_ps(dif, _mm256_set1_ps(.25f)));
    return _mm256_add_ps(_mm256_max_ps(a, b), _mm256_max_ps(c, _mm256_setzero_ps()));
  }
  // x, z: LLR de entrada sistemática (con información a priori) y paridad, K+3. ext: a posteriori de x menos x.
  // apz: a posteriori de la paridad. cod: 0 o 1, cuál de los dos codificadores.
  // El bloque se parte en V ventanas que avanzan a la vez: cada paso depende del anterior, y con varias cadenas
  // independientes la CPU no espera. Los bordes entre ventanas toman la métrica de la iteración anterior. Con bloques
  // cortos, donde esos bordes pesarían, hay una sola ventana y el resultado es el del trellis completo.
  template <int V, bool PARIDAD>
  void siso(const float *x, const float *z, int K, int cod, float *ext, [[maybe_unused]] float *apz) {
    static const trellis T;
    const int L = K / V;
    alfa_.resize(size_t(K));
    const __m256i a0 = entero(T.ant[0]), a1 = entero(T.ant[1]), n0 = entero(T.sig[0]), n1 = entero(T.sig[1]);
    const __m256 u0 = _mm256_load_ps(T.au[0]), u1 = _mm256_load_ps(T.au[1]), w0 = _mm256_load_ps(T.az[0]), w1 = _mm256_load_ps(T.az[1]);
    const __m256 q0 = _mm256_load_ps(T.dz[0]), q1 = _mm256_load_ps(T.dz[1]);
    const __m256 cero = _mm256_setr_ps(0, -1e6f, -1e6f, -1e6f, -1e6f, -1e6f, -1e6f, -1e6f);       // estado 0 seguro
    auto normal = [](__m256 v) { return _mm256_sub_ps(v, _mm256_broadcastss_ps(_mm256_castps256_ps128(v))); };
    __m256 a[V], b[V];
    for (int v = 0; v < V; v++) a[v] = v ? _mm256_load_ps(borde_a_[cod][v].v) : cero;
    for (int k = 0; k < L; k++)
      for (int v = 0; v < V; v++) {
        const int i = v * L + k;
        _mm256_store_ps(alfa_[i].v, a[v]);
        const __m256 lx = _mm256_broadcast_ss(&x[i]), lz = _mm256_broadcast_ss(&z[i]);
        a[v] = maxs(_mm256_add_ps(_mm256_permutevar8x32_ps(a[v], a0), _mm256_add_ps(_mm256_mul_ps(u0, lx), _mm256_mul_ps(w0, lz))),
                    _mm256_add_ps(_mm256_permutevar8x32_ps(a[v], a1), _mm256_add_ps(_mm256_mul_ps(u1, lx), _mm256_mul_ps(w1, lz))));
        if ((k & 7) == 7) a[v] = normal(a[v]);
      }
    for (int v = 0; v + 1 < V; v++) _mm256_store_ps(borde_a_[cod][v + 1].v, normal(a[v]));

    b[V - 1] = cero;                              // la cola termina en el estado 0; su entrada la fija el registro
    for (int k = K + 2; k >= K; k--) {
      alignas(32) float ant[8], r[8];
      _mm256_store_ps(ant, b[V - 1]);
      for (int s = 0; s < 8; s++) {
        const int u = ((s >> 1) ^ s) & 1;
        r[s] = ant[T.sig[u][s]] + (u ? -.5f : .5f) * x[k] + T.dz[u][s] * z[k];
      }
      b[V - 1] = _mm256_load_ps(r);
    }
    for (int v = 0; v + 1 < V; v++) b[v] = _mm256_load_ps(borde_b_[cod][v].v);
    const __m256 z0 = _mm256_cmp_ps(q0, _mm256_setzero_ps(), _CMP_GT_OQ);
    for (int k = L - 1; k >= 0; k--)
      for (int v = 0; v < V; v++) {
        const int i = v * L + k;
        const __m256 lz = _mm256_broadcast_ss(&z[i]), mx = _mm256_set1_ps(.5f * x[i]), al = _mm256_load_ps(alfa_[i].v);
        const __m256 g0 = _mm256_add_ps(_mm256_permutevar8x32_ps(b[v], n0), _mm256_add_ps(mx, _mm256_mul_ps(q0, lz)));
        const __m256 g1 = _mm256_add_ps(_mm256_permutevar8x32_ps(b[v], n1), _mm256_sub_ps(_mm256_mul_ps(q1, lz), mx));
        const __m256 m0 = _mm256_add_ps(al, g0), m1 = _mm256_add_ps(al, g1);
        ext[i] = diferencia(m0, m1) - x[i];
        if constexpr (PARIDAD) apz[i] = diferencia(_mm256_blendv_ps(m1, m0, z0), _mm256_blendv_ps(m0, m1, z0));
        b[v] = maxs(g0, g1);
        if ((k & 7) == 0) b[v] = normal(b[v]);
      }
    for (int v = 1; v < V; v++) _mm256_store_ps(borde_b_[cod][v - 1].v, b[v]);
  }
  static __m256i entero(const int *p) { return _mm256_load_si256(reinterpret_cast<const __m256i *>(p)); }
  // máx* de los carriles de a menos máx* de los de b, reducidos a la vez
  static float diferencia(__m256 a, __m256 b) {
    const __m256 v = maxs(_mm256_unpacklo_ps(a, b), _mm256_unpackhi_ps(a, b));                    // a b a b | a b a b
    const __m256 w = maxs(v, _mm256_permute_ps(v, 0x4E));
    const __m128 r = _mm256_castps256_ps128(maxs(w, _mm256_permute2f128_ps(w, w, 1)));
    return _mm_cvtss_f32(r) - _mm_cvtss_f32(_mm_movehdup_ps(r));
  }
  template <bool PARIDAD>
  void pasar(const float *x, const float *z, int K, int cod, float *ext, float *apz) {
    if (K >= 512) siso<4, PARIDAD>(x, z, K, cod, ext, apz);
    else siso<1, PARIDAD>(x, z, K, cod, ext, apz);
  }

  struct alignas(32) ocho { float v[8]; };
  ocho borde_a_[2][4]{}, borde_b_[2][4]{};
  std::vector<ocho> alfa_;
  int K_ = 0;
  std::vector<int> pi_;
  std::vector<float> xs_, z1_, z2_, xp_, le1_, le2_, la_, ap1_, ap2_, l_;
};

}  // namespace nb::phy
