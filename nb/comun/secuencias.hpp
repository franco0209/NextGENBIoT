// nextGeNBIot, núcleo propio: secuencias y CRC de NB-IoT, escritas desde la especificación.
#pragma once
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace nb {

// Secuencia pseudoaleatoria c(n) de TS 36.211, 7.2, de 32 en 32 bits y sin memoria dinámica (sirve en el hilo de
// radio): el bit j de la k-ésima palabra es c(32k + j).
class gold {
 public:
  explicit gold(uint32_t c_init) : x2_(c_init & 0x7FFFFFFFu) {
    for (int i = 0; i < NC; i++) x2_ = avanzar2(x2_);
  }
  uint32_t palabra() {
    uint32_t s = 0;
    for (int j = 0; j < 32; j++) {
      s |= ((x1_ ^ x2_) & 1u) << j;
      x1_ = avanzar1(x1_);
      x2_ = avanzar2(x2_);
    }
    return s;
  }
  uint8_t bit() {
    const uint8_t b = (x1_ ^ x2_) & 1u;
    x1_ = avanzar1(x1_);
    x2_ = avanzar2(x2_);
    return b;
  }

 private:
  static constexpr int NC = 1600;
  // Los registros guardan x(n..n+30), con x(n) en el bit 0
  static constexpr uint32_t avanzar1(uint32_t x) { return (x >> 1) | ((((x >> 3) ^ x) & 1u) << 30); }
  static constexpr uint32_t avanzar2(uint32_t x) {
    return (x >> 1) | ((((x >> 3) ^ (x >> 2) ^ (x >> 1) ^ x) & 1u) << 30);
  }
  static constexpr uint32_t x1_inicial() {   // x1 empieza siempre en 1: se adelanta Nc al compilar
    uint32_t x = 1;
    for (int i = 0; i < NC; i++) x = avanzar1(x);
    return x;
  }
  uint32_t x1_ = x1_inicial(), x2_;
};

// Secuencia pseudoaleatoria c(n) (TS 36.211, 7.2): devuelve c(0..n-1).
inline std::vector<uint8_t> secuencia_gold(uint32_t c_init, size_t n) {
  gold g(c_init);
  std::vector<uint8_t> c(n);
  for (auto &b : c) b = g.bit();
  return c;
}

// CRC de TS 36.212, 5.1.1, sobre bits, el más significativo primero.
template <unsigned L, uint32_t G>
inline uint32_t crc(std::span<const uint8_t> bits) {
  constexpr uint32_t mascara = (1u << L) - 1;
  uint32_t r = 0;
  for (uint8_t b : bits) {
    const uint32_t alto = ((r >> (L - 1)) ^ b) & 1;
    r = (r << 1) & mascara;
    if (alto) r ^= G;
  }
  return r;
}
inline uint32_t crc24a(std::span<const uint8_t> bits) { return crc<24, 0x864CFB>(bits); }
inline uint32_t crc16(std::span<const uint8_t> bits) { return crc<16, 0x1021>(bits); }

}  // namespace nb
