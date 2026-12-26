// nextGeNBIot, núcleo propio: modulador OFDM de la bajada (TS 36.211 6.12), prefijo cíclico normal.
#pragma once
#include <cstdint>
#include <cstring>
#include "idft.hpp"

namespace nb::radio {

struct Ofdm {
  int fft, cp0, cp;                                         // muestras del símbolo (128 o 512) y de los prefijos

  int subtrama() const { return 14 * fft + 2 * cp0 + 12 * cp; }

  // rejilla: 14 símbolos de fft subportadoras; iq: subtrama() muestras. Cada bit de la escala dobla la amplitud, sin saturar:
  // es lo que hace la radio con el sobrante
  void modular(const std::int32_t *rejilla, std::int32_t *iq, int escala) const {
    for (int l = 0; l < 14; l++, rejilla += fft, iq += fft) {
      const int c = l % 7 ? cp : cp0;
      iq += c;
      if (fft == 512) transformada::idft<512>(rejilla, iq, escala);
      else transformada::idft<128>(rejilla, iq, escala);
      std::memcpy(iq - c, iq + fft - c, std::size_t(c) * sizeof *iq);
    }
  }
};

}  // namespace nb::radio
