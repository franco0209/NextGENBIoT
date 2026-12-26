// nextGeNBIot, núcleo propio: transformada inversa de 128 o 512 puntos en coma fija, con AVX2.
//
// Stockham por radix 4 y un último paso de radix 2, ocho mariposas a la vez. Los datos se recolocan una sola vez, entre el
// segundo paso y el tercero: antes, las ocho comparten giro; después, son ocho giros seguidos. Las mariposas, los giros y los
// redondeos son los de idft128 e idft512 de OAI, así que sale lo mismo bit a bit que al aire el 16-12-2026 (nb/pruebas/radio.cpp).
#pragma once
#include <immintrin.h>
#include <cmath>
#include <cstdint>
#include <numbers>

namespace nb::radio::transformada {

using V = __m256i;                                          // ocho muestras: I y Q de 16 bits cada una

inline V leer(const std::int32_t *p) { return _mm256_loadu_si256(reinterpret_cast<const V *>(p)); }
inline void poner(std::int32_t *p, V x) { _mm256_storeu_si256(reinterpret_cast<V *>(p), x); }

// Los giros del paso que junta R transformadas de L puntos: exp(j2πik/RL) para i = 1..R-1. Va por parejas, lo que hay que
// multiplicar por (I, Q) para sacar cada parte del producto. En Q15 y redondeados hacia abajo, conjugados, como en OAI
template <int R, int L> struct Giros {
  alignas(32) std::int32_t re[R - 1][L], im[R - 1][L];
  Giros() {
    const auto q15 = [](double x) { return int(std::floor(32767 * x + 1e-6)); };
    const auto par = [](int a, int b) { return std::int32_t(std::uint32_t(a) & 0xFFFF) | std::int32_t(std::uint32_t(b) << 16); };
    for (int i = 1; i < R; i++)
      for (int k = 0; k < L; k++) {
        const double a = 2 * std::numbers::pi * i * k / (R * L);
        const int c = q15(std::cos(a)), s = q15(-std::sin(a));
        re[i - 1][k] = par(c, s);
        im[i - 1][k] = par(-s, c);
      }
  }
};
template <int R, int L> inline const Giros<R, L> giros;

struct Ancho { V re, im; };                                 // ocho productos sin redondear
inline Ancho producto(V x, V re, V im) { return {_mm256_madd_epi16(x, re), _mm256_madd_epi16(x, im)}; }
inline V estrechar(V re, V im) {                            // de Q30 a Q15, saturando
  const V orden = _mm256_setr_epi8(0, 1, 8, 9, 2, 3, 10, 11, 4, 5, 12, 13, 6, 7, 14, 15, 0, 1, 8, 9, 2, 3, 10, 11, 4, 5, 12, 13, 6, 7, 14, 15);
  return _mm256_shuffle_epi8(_mm256_packs_epi32(_mm256_srai_epi32(re, 15), _mm256_srai_epi32(im, 15)), orden);
}
inline V por(V x, V re, V im) { const Ancho a = producto(x, re, im); return estrechar(a.re, a.im); }
inline V por_menos_j(V x) {
  const V signo = _mm256_set1_epi32(0x0001FFFF);            // (-I, Q), y cruzadas
  const V cruza = _mm256_setr_epi8(2, 3, 0, 1, 6, 7, 4, 5, 10, 11, 8, 9, 14, 15, 12, 13, 2, 3, 0, 1, 6, 7, 4, 5, 10, 11, 8, 9, 14, 15, 12, 13);
  return _mm256_shuffle_epi8(_mm256_sign_epi16(x, signo), cruza);
}

// Radix 4 con sumas que saturan; las entradas, ya giradas
inline void mariposa(V a, V b, V c, V d, V (&y)[4]) {
  const V ac = _mm256_adds_epi16(a, c), bd = _mm256_adds_epi16(b, d);
  const V resta = _mm256_subs_epi16(a, c), cruz = _mm256_subs_epi16(por_menos_j(b), por_menos_j(d));
  y[0] = _mm256_adds_epi16(ac, bd);
  y[1] = _mm256_subs_epi16(resta, cruz);
  y[2] = _mm256_subs_epi16(ac, bd);
  y[3] = _mm256_adds_epi16(resta, cruz);
}

inline void trasponer(const V (&x)[8], std::int32_t *y, int salto) {
  V a[8], b[8];
  for (int i = 0; i < 8; i += 2) {
    a[i] = _mm256_unpacklo_epi32(x[i], x[i + 1]);
    a[i + 1] = _mm256_unpackhi_epi32(x[i], x[i + 1]);
  }
  for (int i = 0; i < 8; i += 4)
    for (int j = 0; j < 2; j++) {
      b[i + 2 * j] = _mm256_unpacklo_epi64(a[i + j], a[i + j + 2]);
      b[i + 2 * j + 1] = _mm256_unpackhi_epi64(a[i + j], a[i + j + 2]);
    }
  for (int i = 0; i < 4; i++) {
    poner(y + i * salto, _mm256_permute2x128_si256(b[i], b[i + 4], 0x20));
    poner(y + (i + 4) * salto, _mm256_permute2x128_si256(b[i], b[i + 4], 0x31));
  }
}

// x: N subportadoras. y: N muestras, cada componente desplazada «sube» bits a la izquierda sin saturar. No pueden solaparse
template <int N> void idft(const std::int32_t *x, std::int32_t *y, int sube) {
  static_assert(N == 128 || N == 512);
  alignas(32) std::int32_t u[N], v[N];
  V r[4];

  // De 1 a 4 puntos
  for (int q = 0; q < N / 4; q += 8) {
    mariposa(leer(x + q), leer(x + q + N / 4), leer(x + q + N / 2), leer(x + q + 3 * N / 4), r);
    for (int j = 0; j < 4; j++) poner(u + j * (N / 4) + q, r[j]);
  }

  // De 4 a 16. Desde aquí cada transformada va seguida: por eso se traspone
  const auto &g = giros<4, 4>;
  for (int q = 0; q < N / 16; q += 8) {
    V t[2][8];
    for (int k = 0; k < 4; k++) {
      const std::int32_t *e = u + k * (N / 4) + q;
      V z[4] = {leer(e)};
      for (int i = 1; i < 4; i++) z[i] = por(leer(e + i * (N / 16)), _mm256_set1_epi32(g.re[i - 1][k]), _mm256_set1_epi32(g.im[i - 1][k]));
      mariposa(z[0], z[1], z[2], z[3], r);
      for (int j = 0; j < 4; j++) t[j / 2][k + j % 2 * 4] = r[j];
    }
    trasponer(t[0], v + 16 * q, 16);
    trasponer(t[1], v + 16 * q + 8, 16);
  }

  // De 16 a 64, y entre 8
  const auto &h = giros<4, 16>;
  for (int q = 0; q < N / 64; q++)
    for (int k = 0; k < 16; k += 8) {
      const std::int32_t *e = v + 16 * q + k;
      V z[4] = {leer(e)};
      for (int i = 1; i < 4; i++) z[i] = por(leer(e + i * (N / 4)), leer(h.re[i - 1] + k), leer(h.im[i - 1] + k));
      mariposa(z[0], z[1], z[2], z[3], r);
      for (int j = 0; j < 4; j++) poner(u + 64 * q + 16 * j + k, _mm256_srai_epi16(r[j], 3));
    }

  // De 64 a 256, y entre 2. Esta mariposa suma antes de redondear
  const std::int32_t *w = u;
  if constexpr (N == 512) {
    const auto &f = giros<4, 64>;
    for (int q = 0; q < 2; q++)
      for (int k = 0; k < 64; k += 8) {
        const std::int32_t *e = u + 64 * q + k;
        const auto z = [&](int i) { return producto(leer(e + i * 128), leer(f.re[i - 1] + k), leer(f.im[i - 1] + k)); };
        const Ancho a = z(1), b = z(2), c = z(3);
        const V mas_re = _mm256_add_epi32(a.re, c.re), mas_im = _mm256_add_epi32(a.im, c.im);
        const V menos_re = _mm256_sub_epi32(a.re, c.re), menos_im = _mm256_sub_epi32(a.im, c.im);
        const auto sale = [&](int j, V re, V im) {
          poner(v + 256 * q + 64 * j + k, _mm256_srai_epi16(_mm256_add_epi16(leer(e), estrechar(re, im)), 1));
        };
        sale(0, _mm256_add_epi32(b.re, mas_re), _mm256_add_epi32(b.im, mas_im));
        sale(1, _mm256_sub_epi32(_mm256_sub_epi32(c.im, b.re), a.im), _mm256_sub_epi32(menos_re, b.im));
        sale(2, _mm256_sub_epi32(b.re, mas_re), _mm256_sub_epi32(b.im, mas_im));
        sale(3, _mm256_sub_epi32(menos_im, b.re), _mm256_sub_epi32(_mm256_sub_epi32(c.re, b.im), a.re));
      }
    w = v;
  }

  // Las dos mitades, y entre raíz de 2
  const auto &m = giros<2, N / 2>;
  const V uno = _mm256_set1_epi32(0x00007FFF), raiz = _mm256_set1_epi16(23170);
  const __m128i bits = _mm_cvtsi32_si128(1 + sube);
  for (int k = 0; k < N / 2; k += 8) {
    const V e = leer(w + k);
    const Ancho a = producto(e, uno, _mm256_slli_epi32(uno, 16)), b = producto(leer(w + N / 2 + k), leer(m.re[0] + k), leer(m.im[0] + k));
    const auto sale = [&](V re, V im) { return _mm256_sll_epi16(_mm256_mulhi_epi16(estrechar(re, im), raiz), bits); };
    poner(y + k, sale(_mm256_add_epi32(a.re, b.re), _mm256_add_epi32(a.im, b.im)));
    poner(y + N / 2 + k, sale(_mm256_sub_epi32(a.re, b.re), _mm256_sub_epi32(a.im, b.im)));
  }
}

}  // namespace nb::radio::transformada
