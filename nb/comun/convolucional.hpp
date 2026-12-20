// nextGeNBIot, núcleo propio: código convolucional con cola circular (TS 36.212, 5.1.3.1) y su adaptación de tasa
// (5.1.4.2). Lo usan NPBCH, NPDCCH y NPDSCH. Sin memoria dinámica: sirve en el hilo de radio.
#pragma once
#include <array>
#include <bit>
#include <cstdint>
#include <span>
#include <stdexcept>

namespace nb {

inline constexpr int CC_MAX_K = 704;   // NPDSCH: bloque de 680 bits y 24 de CRC (múltiplo de 32)

// e(0..E-1) de c(0..K-1): codifica, intercala por subbloques y lee el búfer circular desde el principio.
inline void codificar_cc(std::span<const uint8_t> c, std::span<uint8_t> e) {
  const int K = int(c.size()), E = int(e.size());
  if (K < 6 || K > CC_MAX_K) throw std::invalid_argument("tamaño de bloque convolucional");
  // Polinomios 133, 171 y 165 (octal). En el registro, el bit 6 es la entrada actual y el bit 6-j la de hace j.
  static constexpr unsigned G[3] = {0133, 0171, 0165};
  // Cola circular: el registro empieza con los seis últimos bits del bloque
  unsigned r = 0;
  for (int j = 1; j <= 6; j++) r |= unsigned(c[size_t(K - j)] & 1) << (7 - j);
  std::array<uint8_t, 3 * CC_MAX_K> d;                       // d_i(k) en d[i K + k]
  for (int k = 0; k < K; k++) {
    r = (r >> 1) | (unsigned(c[size_t(k)] & 1) << 6);
    for (int i = 0; i < 3; i++) d[size_t(i * K + k)] = uint8_t(std::popcount(r & G[i]) & 1);
  }
  // Intercalado por subbloques: R filas de 32 columnas, ND bits de relleno al principio, columnas permutadas
  static constexpr int P[32] = {1, 17, 9, 25, 5, 21, 13, 29, 3, 19, 11, 27, 7, 23, 15, 31,
                                0, 16, 8, 24, 4, 20, 12, 28, 2, 18, 10, 26, 6, 22, 14, 30};
  constexpr uint8_t NULO = 2;
  const int R = (K + 31) / 32, KP = 32 * R, ND = KP - K, Kw = 3 * KP;
  std::array<uint8_t, 3 * CC_MAX_K> w;
  for (int i = 0; i < 3; i++)
    for (int k = 0; k < KP; k++) {
      const int y = P[k / R] + 32 * (k % R);
      w[size_t(i * KP + k)] = y < ND ? NULO : d[size_t(i * K + y - ND)];
    }
  for (int k = 0, j = 0; k < E; j = j + 1 == Kw ? 0 : j + 1)
    if (w[size_t(j)] != NULO) e[size_t(k++)] = w[size_t(j)];
}

}  // namespace nb
