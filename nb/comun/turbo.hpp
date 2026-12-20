// nextGeNBIot, núcleo propio: código turbo y adaptación de tasa (TS 36.212, 5.1.3.2 y 5.1.4.1).
#pragma once
#include <algorithm>
#include <cstdint>
#include <span>
#include <stdexcept>
#include <vector>

namespace nb {

struct qpp { int K, f1, f2; };
inline constexpr qpp TABLA_QPP[] = {
#include "tabla_qpp.inc"
};

inline const qpp &parametros_qpp(int K) {
  for (const auto &q : TABLA_QPP) if (q.K == K) return q;
  throw std::invalid_argument("tamaño de bloque turbo inexistente");
}
inline std::vector<int> entrelazador_qpp(int K) {
  const auto &q = parametros_qpp(K);
  std::vector<int> pi(K);
  for (int64_t i = 0; i < K; i++) pi[i] = int((q.f1 * i + q.f2 * i * i) % K);
  return pi;
}

// Codifica K bits; devuelve d(0), d(1) y d(2) seguidos, de K+4 bits cada uno (con la terminación repartida).
inline std::vector<uint8_t> codificar_turbo(std::span<const uint8_t> c) {
  const int K = int(c.size()), D = K + 4;
  std::vector<uint8_t> d(3 * D);
  const auto pi = entrelazador_qpp(K);
  uint8_t cola[12];
  auto rsc = [&](auto entrada, uint8_t *paridad, uint8_t *fin) {   // g0 = 1+D²+D³, g1 = 1+D+D³
    uint8_t s1 = 0, s2 = 0, s3 = 0;
    for (int k = 0; k < K; k++) {
      const uint8_t a = entrada(k) ^ s2 ^ s3;
      paridad[k] = a ^ s1 ^ s3;
      s3 = s2; s2 = s1; s1 = a;
    }
    for (int k = 0; k < 3; k++) {                                  // terminación: x = s2^s3, a = 0
      fin[2 * k] = s2 ^ s3;
      fin[2 * k + 1] = s1 ^ s3;
      s3 = s2; s2 = s1; s1 = 0;
    }
  };
  for (int k = 0; k < K; k++) d[k] = c[k];
  rsc([&](int k) { return c[k]; }, &d[D], cola);
  rsc([&](int k) { return c[pi[k]]; }, &d[2 * D], cola + 6);
  // d(0): x_K, z_K+1, x'_K, z'_K+1 · d(1): z_K, x_K+2, z'_K, x'_K+2 · d(2): x_K+1, z_K+2, x'_K+1, z'_K+2
  for (int i = 0; i < 4; i++) { d[K + i] = cola[3 * i]; d[D + K + i] = cola[3 * i + 1]; d[2 * D + K + i] = cola[3 * i + 2]; }
  return d;
}

// Adaptación de tasa de un solo bloque: posición en d (0..3(K+4)-1) del bit transmitido k = 0..E-1. El emisor lee
// e[k] = d[pos[k]]; el receptor acumula llr_d[pos[k]] += llr[k], y así combina repeticiones y retransmisiones.
inline std::vector<int> adaptar_tasa(int K, int E, int rv) {
  static constexpr int P[32] = {0,16,8,24,4,20,12,28,2,18,10,26,6,22,14,30,1,17,9,25,5,21,13,29,3,19,11,27,7,23,15,31};
  const int D = K + 4, R = (D + 31) / 32, KP = 32 * R, ND = KP - D;
  std::vector<int> w(3 * KP, -1);
  for (int k = 0; k < KP; k++) {
    const int y = P[k / R] + 32 * (k % R);                          // v(0) y v(1): por columnas permutadas
    const int y2 = (P[k / R] + 32 * (k % R) + 1) % KP;              // v(2): además desplazado uno
    if (y >= ND) { w[k] = y - ND; w[KP + 2 * k] = D + y - ND; }
    if (y2 >= ND) w[KP + 2 * k + 1] = 2 * D + y2 - ND;
  }
  const int Ncb = 3 * KP, k0 = R * (2 * ((Ncb + 8 * R - 1) / (8 * R)) * rv + 2);
  std::vector<int> pos(E);
  for (int k = 0, j = 0; k < E; j++)
    if (const int p = w[(k0 + j) % Ncb]; p >= 0) pos[k++] = p;
  return pos;
}

}  // namespace nb
