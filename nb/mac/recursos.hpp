// nextGeNBIot: qué subtramas están libres en bajada y en subida. Sin OAI ni estado global.
// El tiempo es un contador de subtramas que no da la vuelta: la hipertrama solo existe en la interfaz (nb_mac.cpp).
#pragma once
#include <algorithm>
#include <cstdint>
#include <optional>
#include <vector>
#include "nb_mac.h"

namespace nb::mac {

using Sf = std::int64_t;
struct Tramo { Sf ini, fin; };   // las dos incluidas

// Subtramas de bajada: las reservadas y hasta dónde se puede programar. NPBCH, NPSS, NSSS y SIB1 no cuentan como bajada
class Bajada {
 public:
  explicit Bajada(const nb_mac_config_t &c) : c_(c) {}

  bool sib1(Sf t) const {
    const Sf trama = t / 10 % c_.sib1_periodo - c_.sib1_inicio;
    return t % 10 == 4 && trama >= 0 && trama < 16 && trama % 2 == 0;
  }
  bool util(Sf t) const {
    const int s = t % 10;
    return s != 0 && s != 5 && !(s == 9 && t / 10 % 2 == 0) && !sib1(t);
  }
  Sf siguiente(Sf t) const { while (!util(t)) t++; return t; }

  // n subtramas útiles seguidas a partir de t, si están libres
  std::optional<Tramo> hueco(Sf t, int n) const {
    Tramo r{siguiente(t), 0};
    r.fin = r.ini;
    while (--n > 0) r.fin = siguiente(r.fin + 1);
    if (r.fin > horizonte_) return {};
    for (const Tramo &o : ocupado_)
      if (r.ini <= o.fin && r.fin >= o.ini) return {};
    return r;
  }
  void reservar(Tramo r) { ocupado_.push_back(r); }
  void olvidar(Sf ahora) { std::erase_if(ocupado_, [=](const Tramo &o) { return o.fin < ahora; }); }

  Sf horizonte() const { return horizonte_; }
  void horizonte(Sf t) { horizonte_ = t; }

 private:
  const nb_mac_config_t &c_;
  std::vector<Tramo> ocupado_;
  Sf horizonte_ = 0;
};

// Subida: tonos de 15 kHz. El NPRACH ocupa los tonos 0 a 2 al empezar cada periodo; el receptor es uno
class Subida {
 public:
  struct Turno { Sf ini, fin; int tono; };
  explicit Subida(const nb_mac_config_t &c) : c_(c) {}

  // El primer tono libre de 0 a 2 durante n subtramas
  std::optional<Turno> junto_al_nprach(Sf t, int n) const {
    const Sf fin = t + n - 1;
    if (t / c_.nprach_periodo != fin / c_.nprach_periodo || t % c_.nprach_periodo < c_.nprach_ocupa) return {};
    for (int tono = 0; tono < 3; tono++)
      if (libre(t, fin, tono)) return Turno{t, fin, tono};
    return {};
  }
  // Datos: por el tono apartado del NPRACH si está permitido (ul_en_nprach), también mientras dura
  std::optional<Turno> datos(Sf t, int n) const {
    if (c_.tono_apartado < 0) return junto_al_nprach(t, n);
    if (!libre(t, t + n - 1, c_.tono_apartado)) return {};
    return Turno{t, t + n - 1, c_.tono_apartado};
  }
  void reservar(Turno r) { turnos_.push_back(r); }
  void olvidar(Sf ahora) { std::erase_if(turnos_, [=](const Turno &o) { return o.fin + 1 < ahora; }); }

 private:
  bool libre(Sf ini, Sf fin, int tono) const {
    return std::ranges::none_of(turnos_, [&](const Turno &o) {
      if (o.tono == tono && ini <= o.fin && fin >= o.ini) return true;
      return c_.un_receptor && ini <= o.fin + 1 && fin + 1 >= o.ini;   // con una subtrama entre recepción y recepción
    });
  }
  const nb_mac_config_t &c_;
  std::vector<Turno> turnos_;
};

}  // namespace nb::mac
