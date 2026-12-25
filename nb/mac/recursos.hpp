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
    const Tramo r = seguidas(t, n);
    if (r.fin > horizonte_ || std::ranges::any_of(ocupado_, [&](const Tramo &o) { return pisa(r, o); })) return {};
    return r;
  }
  // El primer candidato libre del espacio de búsqueda que empieza en k0: r repeticiones a partir de cada r (TS 36.213
  // 16.6). Las subtramas de los SIB no cuentan: pasado uno, los candidatos caen en otro sitio y no se busca más
  std::optional<Tramo> candidato(Sf k0, int r, int rmax) const {
    Sf t = k0;
    for (int u = 0; u < rmax / r; u++) {
      const Tramo c = seguidas(t, r);
      if (c.fin > horizonte_ || std::ranges::any_of(si_, [&](const Tramo &o) { return pisa({k0, c.fin}, o); })) return {};
      if (const auto x = hueco(t, r)) return x;
      t = c.fin + 1;
    }
    return {};
  }
  // n subtramas tras un retardo de k0 subtramas NB-IoT contadas desde t (TS 36.213 16.4.1). Si por medio cae un SIB, no
  std::optional<Tramo> tras(Sf t, int k0, int n) const {
    Sf ini = siguiente(t);
    for (int i = 0; i < k0; i++) ini = siguiente(ini + 1);
    if (k0 && std::ranges::any_of(si_, [&](const Tramo &o) { return pisa({t, ini}, o); })) return {};
    return hueco(ini, n);
  }
  // n subtramas útiles desde t sin contar las de los SIB (TS 36.213 16.4.1 y 16.6), libres o no
  Tramo sin_si(Sf t, int n) const {
    const auto vale = [&](Sf x) { return util(x) && std::ranges::none_of(si_, [=](const Tramo &o) { return x >= o.ini && x <= o.fin; }); };
    while (!vale(t)) t++;
    Tramo r{t, t};
    while (--n > 0) do r.fin++; while (!vale(r.fin));
    return r;
  }
  bool solo_si(Tramo r) const {                            // ¿no lo ocupa nadie más que los SIB?
    const auto cuantos = [&](const auto &v) { return std::ranges::count_if(v, [&](const Tramo &o) { return pisa(r, o); }); };
    return cuantos(ocupado_) == cuantos(si_);
  }
  void reservar(Tramo r, bool si = false) { ocupado_.push_back(r); if (si) si_.push_back(r); }
  void olvidar(Sf ahora) {
    for (auto *v : {&ocupado_, &si_}) std::erase_if(*v, [=](const Tramo &o) { return o.fin < ahora; });
  }

  Sf horizonte() const { return horizonte_; }
  void horizonte(Sf t) { horizonte_ = t; }

 private:
  Tramo seguidas(Sf t, int n) const {
    Tramo r{siguiente(t), 0};
    r.fin = r.ini;
    while (--n > 0) r.fin = siguiente(r.fin + 1);
    return r;
  }
  static bool pisa(const Tramo &a, const Tramo &b) { return a.ini <= b.fin && a.fin >= b.ini; }

  const nb_mac_config_t &c_;
  std::vector<Tramo> ocupado_, si_;
  Sf horizonte_ = 0;
};

// Subida: tonos de 15 kHz. El NPRACH ocupa los tonos 0 a 2 al empezar cada periodo; el receptor es uno
class Subida {
 public:
  struct Turno { Sf ini, fin; int tono; };
  explicit Subida(const nb_mac_config_t &c) : c_(c) {}

  // Por un tono de los del NPRACH, durante n subtramas que no lo pisen
  std::optional<Turno> junto_al_nprach(Sf t, int n) const {
    const Sf fin = t + n - 1;
    if (t / c_.nprach_periodo != fin / c_.nprach_periodo || t % c_.nprach_periodo < c_.nprach_ocupa) return {};
    if (!libre(t, fin)) return {};
    return Turno{t, fin, 0};
  }
  // Datos: por el tono apartado del NPRACH si está permitido (ul_en_nprach), también mientras dura
  std::optional<Turno> datos(Sf t, int n) const {
    if (c_.tono_apartado < 0) return junto_al_nprach(t, n);
    if (!libre(t, t + n - 1)) return {};
    return Turno{t, t + n - 1, c_.tono_apartado};
  }
  void reservar(Turno r) { turnos_.push_back(r); }
  void olvidar(Sf ahora) { std::erase_if(turnos_, [=](const Turno &o) { return o.fin + 1 < ahora; }); }

 private:
  // El receptor atiende una subida a la vez, sea de quien sea, y con una subtrama entre recepción y recepción
  bool libre(Sf ini, Sf fin) const {
    return std::ranges::none_of(turnos_, [&](const Turno &o) { return ini <= o.fin + 1 && fin + 1 >= o.ini; });
  }
  const nb_mac_config_t &c_;
  std::vector<Turno> turnos_;
};

}  // namespace nb::mac
