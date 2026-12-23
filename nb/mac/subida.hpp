// nextGeNBIot: duración de las concesiones de subida (NPUSCH formato 1, un tono de 15 kHz). Sin OAI ni estado global.
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <optional>
#include "nb_mac.h"

namespace nb::mac {

inline constexpr std::array N_RU{1, 2, 3, 4, 5, 6, 8, 10};          // TS 36.213 tabla 16.5.1.1-2
inline constexpr int MCS_MIN = 3, MCS_MAX = 10;                      // 0 y 1 son BPSK y 2 lo usa el Msg3
// TS 36.213 tabla 16.5.1.2-2; con un tono y MCS >= 3, I_TBS = I_MCS (tabla 16.5.1.2-1)
inline constexpr int TBS[MCS_MAX - MCS_MIN + 1][8] = {
    {40, 104, 176, 208, 256, 328, 440, 568},  {56, 120, 208, 256, 328, 408, 552, 680},
    {72, 144, 224, 328, 424, 504, 680, 872},  {88, 176, 256, 392, 504, 600, 808, 1000},
    {104, 224, 328, 472, 584, 712, 1000, 1224}, {120, 256, 392, 536, 680, 808, 1096, 1384},
    {136, 296, 456, 616, 776, 936, 1256, 1544}, {144, 328, 504, 680, 872, 1000, 1384, 1736}};
inline constexpr int BITS_MAX = 1000;                                // un UE Cat-NB1 no admite más (O24)
inline constexpr int BITS_MSG3 = 88;                                 // la capa física toma los bloques de 11 bytes por un Msg3

// SNR por tono (dB) con que el receptor pierde como mucho 1 bloque de cada 10 en canal fijo: capacidad de QPSK para esa
// tasa de código más 4 dB. nb/pruebas/concesion.cpp lo comprueba con el receptor de verdad.
inline double snr_necesaria(int tbs, int n_ru) {
  const double tasa = (tbs + 24) / (192.0 * n_ru);
  return 10 * std::log10(std::exp2(2 * tasa) - 1) + 4;
}
inline constexpr double MARGEN = 8;                                  // para un canal que varía (docs/subida.md: 9 dB en el Msg3)

inline nb_mac_concesion_t concesion(int bytes, std::optional<double> snr) {
  const int bits = std::clamp(bytes, 1, BITS_MAX / 8) * 8;
  int m = MCS_MIN;                                                   // la de siempre: el MCS más bajo en que cabe
  while (TBS[m - MCS_MIN][7] < bits) m++;
  int i = 0;
  while (TBS[m - MCS_MIN][i] < bits) i++;
  nb_mac_concesion_t mejor{m, i, N_RU[i], TBS[m - MCS_MIN][i]};
  if (!snr) return mejor;
  // Una más corta que la señal aguante. De menos a más MCS: a igual duración queda la más robusta
  for (m = MCS_MIN; m <= MCS_MAX; m++)
    for (i = 0; i < 8 && N_RU[i] < mejor.n_ru; i++) {
      const int t = TBS[m - MCS_MIN][i];
      if (t >= bits && t <= BITS_MAX && t != BITS_MSG3 && snr_necesaria(t, N_RU[i]) + MARGEN <= *snr) mejor = {m, i, N_RU[i], t};
    }
  return mejor;
}

// Señal de un módem: baja en cuanto se mide peor y sube despacio; cada bloque perdido cuesta 6 dB
class Senal {
 public:
  void medida(double snr, bool recibido) {
    if (!recibido) { if (snr_) *snr_ -= 6; }
    else if (std::isfinite(snr)) snr_ = snr_ ? std::min(snr, *snr_ + 2) : snr;
  }
  void olvidar() { snr_.reset(); }
  std::optional<double> snr() const { return snr_; }

 private:
  std::optional<double> snr_;
};

}  // namespace nb::mac
