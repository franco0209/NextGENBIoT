// nextGeNBIot, núcleo propio: modulador OFDM de la bajada (TS 36.211 6.12), prefijo cíclico normal.
#pragma once
#include <immintrin.h>
#include <cstdint>
#include <cstring>

namespace nb::radio {

// Desplaza a la izquierda cada componente de 16 bits, sin saturar: es lo que hace la radio con el sobrante
inline void escalar(std::int32_t *iq, int n, int bits) {
  if (bits == 0) return;
  const __m128i d = _mm_cvtsi32_si128(bits);
  int i = 0;
  for (; i + 8 <= n; i += 8) {
    auto *p = reinterpret_cast<__m256i *>(iq + i);
    _mm256_storeu_si256(p, _mm256_sll_epi16(_mm256_loadu_si256(p), d));
  }
  for (; i < n; i++) iq[i] = _mm_cvtsi128_si32(_mm_sll_epi16(_mm_cvtsi32_si128(iq[i]), d));
}

struct Ofdm {
  int fft, cp0, cp;                                         // muestras del símbolo y de los prefijos
  void (*idft)(std::int16_t *, std::int16_t *, int);

  int subtrama() const { return 14 * fft + 2 * cp0 + 12 * cp; }

  // rejilla: 14 símbolos de fft subportadoras, alineada a 32 bytes; iq: subtrama() muestras
  void modular(std::int32_t *rejilla, std::int32_t *iq, int escala) const {
    alignas(32) std::int32_t t[512];
    std::int32_t *p = iq;
    for (int l = 0; l < 14; l++) {
      const int c = l % 7 ? cp : cp0;
      idft(reinterpret_cast<std::int16_t *>(rejilla + l * fft), reinterpret_cast<std::int16_t *>(t), 1);
      std::memcpy(p, t + fft - c, std::size_t(c) * sizeof *p);
      std::memcpy(p + c, t, std::size_t(fft) * sizeof *p);
      p += c + fft;
    }
    escalar(iq, subtrama(), escala);
  }
};

}  // namespace nb::radio
