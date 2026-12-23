// nextGeNBIot: cabecera de los bloques MAC de subida (TS 36.321, 6.1.2). Llega por radio: no se lee nada fuera del bloque.
#pragma once
#include <array>
#include <cstdint>
#include <span>

namespace nb::mac {

enum Lcid { CCCH = 0, SRB1 = 1, SRB1BIS = 3, PHR = 26, C_RNTI = 27, BSR_TRUNCADO = 28, BSR_CORTO = 29, BSR_LARGO = 30, RELLENO = 31 };

struct Parte { int lcid; std::span<const std::uint8_t> datos; };
struct Bloque {
  int n = 0;
  std::array<Parte, 10> partes;   // en el orden en que vienen: primero los elementos de control
  auto begin() const { return partes.begin(); }
  auto end() const { return partes.begin() + n; }
  bool lleva(int lcid) const { for (const Parte &p : *this) if (p.lcid == lcid) return true; return false; }
};

// Vacío si la cabecera no cuadra con el tamaño del bloque
inline Bloque leer(std::span<const std::uint8_t> b) {
  constexpr int MAX = 5;                                   // de cada clase
  struct Hueco { int lcid, n; };
  std::array<Hueco, MAX> control{}, sdu{};
  std::size_t leidos = 0, contenido = 0;
  int nc = 0, ns = 0;
  for (bool sigue = true; sigue;) {
    if (leidos >= b.size()) return {};
    const int lcid = b[leidos] & 0x1F;
    sigue = b[leidos] & 0x20;
    leidos++;
    if (lcid < 25) {
      std::size_t n;
      if (!sigue) {                                        // la última ocupa lo que queda
        if (leidos + contenido > b.size()) return {};
        n = b.size() - leidos - contenido;
      } else {
        if (leidos >= b.size()) return {};
        n = b[leidos] & 0x7F;
        if (b[leidos++] & 0x80) {
          if (leidos >= b.size()) return {};
          n = n << 8 | b[leidos++];
        }
      }
      if (ns == MAX) return {};
      sdu[ns++] = {lcid, int(n)};
      contenido += n;
    } else if (lcid != RELLENO) {
      if (nc == MAX) return {};
      const int n = lcid == BSR_LARGO ? 3 : lcid == C_RNTI ? 2 : lcid == PHR || lcid == BSR_TRUNCADO || lcid == BSR_CORTO ? 1 : 0;
      control[nc++] = {lcid, n};
      contenido += n;
    }
    if (leidos + contenido > b.size()) return {};
  }
  Bloque r;
  const auto anade = [&](Hueco h) { r.partes[r.n++] = {h.lcid, b.subspan(leidos, h.n)}; leidos += h.n; };
  for (int i = 0; i < nc; i++) anade(control[i]);
  for (int i = 0; i < ns; i++) anade(sdu[i]);
  return r;
}

}  // namespace nb::mac
