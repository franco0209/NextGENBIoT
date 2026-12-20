// nextGeNBIot, núcleo propio: secuencias y CRC de NB-IoT, escritas desde la especificación.
#pragma once
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace nb {

// Secuencia pseudoaleatoria c(n) (TS 36.211, 7.2): devuelve c(0..n-1).
inline std::vector<uint8_t> secuencia_gold(uint32_t c_init, size_t n) {
  constexpr size_t NC = 1600;
  uint32_t x1 = 1, x2 = c_init;                       // bits i..i+30
  auto avanzar = [&] {
    const uint32_t n1 = ((x1 >> 3) ^ x1) & 1, n2 = ((x2 >> 3) ^ (x2 >> 2) ^ (x2 >> 1) ^ x2) & 1;
    x1 = (x1 >> 1) | (n1 << 30);
    x2 = (x2 >> 1) | (n2 << 30);
  };
  for (size_t i = 0; i < NC; i++) avanzar();
  std::vector<uint8_t> c(n);
  for (auto &b : c) { b = (x1 ^ x2) & 1; avanzar(); }
  return c;
}

// CRC24A (TS 36.212, 5.1.1) sobre bits, el más significativo primero.
inline uint32_t crc24a(std::span<const uint8_t> bits) {
  uint32_t r = 0;
  for (uint8_t b : bits) {
    const uint32_t alto = ((r >> 23) ^ b) & 1;
    r = (r << 1) & 0xFFFFFF;
    if (alto) r ^= 0x864CFB;
  }
  return r;
}

}  // namespace nb
