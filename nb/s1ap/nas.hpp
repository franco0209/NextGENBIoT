// nextGeNBIot: la petición de información ESM dentro de un Attach Request (TS 24.301 8.2.4 y 8.3.20)
#pragma once
#include <cstdint>
#include <span>

namespace nb::s1ap {

inline bool sin_info_esm(std::span<uint8_t> nas) {
  // Sin proteger (cabecera de seguridad 0, EMM) y Attach Request
  if (nas.size() < 4 || nas[0] != 0x07 || nas[1] != 0x41) return false;
  size_t p = 3;                                         // tras el tipo de attach y el KSI
  for (int k = 0; k < 2; k++) {                         // identidad EPS y capacidades de red: longitud y valor
    if (p >= nas.size()) return false;
    p += 1 + nas[p];
  }
  if (p + 2 > nas.size()) return false;
  const size_t largo = (size_t)nas[p] << 8 | nas[p + 1];
  p += 2;
  if (largo > nas.size() - p) return false;
  const auto esm = nas.subspan(p, largo);
  // PDN Connectivity Request: discriminador ESM, PTI, tipo de mensaje y tipo de PDN; detrás, los opcionales
  if (esm.size() < 4 || (esm[0] & 0x0F) != 0x02 || esm[2] != 0xD0) return false;
  for (size_t q = 4; q < esm.size();) {
    if (esm[q] >> 4 == 0xD) {
      if (!(esm[q] & 1)) return false;
      esm[q] &= 0xFE;
      return true;
    }
    if (esm[q] & 0x80) { q++; continue; }               // tipo y valor en un octeto
    if (q + 1 >= esm.size()) return false;
    q += 2 + esm[q + 1];                                // tipo, longitud y valor
  }
  return false;
}

}  // namespace nb::s1ap
