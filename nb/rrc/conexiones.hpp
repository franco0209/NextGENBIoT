// nextGeNBIot: tabla de conexiones RRC de NB-IoT y lo que se hace con cada evento (ver nb_rrc.h). Sin memoria dinámica.
//
//   Libre --Msg3--> EsperaMsg5 --Msg5--> Conectada --orden del MME--> Libre
//
// Un Msg3 con el RNTI o la identidad de una conexión que ya existe empieza otra: nada de la anterior pasa a la nueva.
#pragma once
#include "nb_rrc.h"
#include <algorithm>
#include <array>
#include <cstring>
#include <optional>
#include <span>

namespace nb::rrc {

enum class Estado : uint8_t { Libre, EsperaMsg5, Conectada };

struct Conexion {
  Estado estado = Estado::Libre;
  uint16_t rnti = 0;
  nb_rrc_identidad_t identidad{};
  uint8_t causa = 0;
  std::optional<uint32_t> s1;          // desde el Initial UE Message
  uint32_t orden = 0;                  // para echar a la que más lleva esperando el Msg5
};

inline bool misma(const nb_rrc_identidad_t &a, const nb_rrc_identidad_t &b) {
  if (a.tipo != b.tipo) return false;
  return a.tipo == NB_RRC_ID_S_TMSI ? a.mmec == b.mmec && a.m_tmsi == b.m_tmsi : a.aleatoria == b.aleatoria;
}

class Conexiones {
 public:
  Conexiones(const nb_rrc_salida_t &s, uint32_t semilla) : sal_(s), s1_(semilla) {}

  int peticion(uint16_t rnti, const nb_rrc_identidad_t &id, uint8_t causa) {
    // Primero la del mismo RNTI; si no, la de la misma identidad (el módem ha vuelto con otro RNTI)
    int i = buscar([&](const Conexion &c) { return c.rnti == rnti; });
    if (const int j = buscar([&](const Conexion &c) { return misma(c.identidad, id); }); j >= 0 && j != i) {
      olvidar(j);
      if (i < 0) i = j;
    }
    if (i >= 0) olvidar(i);
    if (i < 0) i = hueco();
    if (i < 0) { sal_.aviso(rnti, "no caben más conexiones", NB_RRC_MAX_UE); return -1; }

    Conexion &c = tabla_[i];
    c.rnti = rnti; c.identidad = id; c.causa = causa; c.orden = ++orden_;
    c.estado = Estado::EsperaMsg5;
    transaccion();                       // la del Msg4, que siempre lleva 0: así los demás mensajes siguen su cuenta
    return 0;
  }

  int subida(uint16_t rnti, const nb_rrc_ul_t &m) {
    const int i = buscar([&](const Conexion &c) { return c.rnti == rnti; });
    if (i < 0) { sal_.aviso(rnti, "UL-DCCH-NB sin conexión", m.original); return -1; }
    Conexion &c = tabla_[i];

    if (m.tipo == NB_RRC_UL_SETUP_COMPLETE && c.estado == Estado::EsperaMsg5) {
      do {
        s1_ = (s1_ + 1) & 0xFFFFFF;                    // 24 bits
      } while (s1_ < NB_RRC_S1_MIN || del_mme(s1_) >= 0);
      c.s1 = s1_;
      c.estado = Estado::Conectada;
      const nb_rrc_inicial_t ini{s1_, rnti, c.causa, c.identidad, m.mme, m.nas};
      sal_.s1_inicial(&ini);
      return 0;
    }
    if (m.tipo == NB_RRC_UL_NAS && c.estado == Estado::Conectada) {
      sal_.s1_nas(*c.s1, m.nas);
      return 0;
    }
    // Ni seguridad AS, ni reconfiguración, ni capacidades: con CP-CIoT nadie las ha pedido
    sal_.aviso(rnti, "UL-DCCH-NB descartado: no toca ahora", m.original);
    return -1;
  }

  int bajada_nas(uint32_t s1, nb_rrc_nas_t nas) {
    const int i = del_mme(s1);
    if (i < 0) { sal_.s1_nas_no_entregado(s1, nas); return -1; }
    return enviar(tabla_[i], nas);
  }

  int contexto_inicial(uint32_t s1, std::span<const nb_rrc_portador_t> pide) {
    const int i = del_mme(s1);
    if (i < 0) { sal_.aviso(0, "Initial Context Setup de una conexión que no existe", (int)s1); return -1; }
    Conexion &c = tabla_[i];
    if (pide.size() > (size_t)NB_RRC_MAX_PORTADORES) {
      sal_.aviso(c.rnti, "Initial Context Setup con demasiados portadores", (int)pide.size());
      pide = pide.first(NB_RRC_MAX_PORTADORES);
    }
    for (const nb_rrc_portador_t &q : pide)
      if (q.nas.p && q.nas.n) enviar(c, q.nas);
    sal_.s1_contexto_hecho(s1, pide.data(), (int)pide.size());
    return 0;
  }

  int liberar(uint32_t s1) {
    const int i = del_mme(s1);
    if (i < 0) {                         // ya no está (se perdió, o el módem volvió a entrar): para el MME, liberada
      sal_.s1_liberado(s1);
      return -1;
    }
    sal_.enviar_liberacion(tabla_[i].rnti, transaccion());
    tabla_[i].s1.reset();                // la ha acabado el MME: no hay que avisarle
    olvidar(i);
    sal_.s1_liberado(s1);
    return 0;
  }

  int perdido(uint16_t rnti) {
    const int i = buscar([&](const Conexion &c) { return c.rnti == rnti; });
    if (i < 0) return -1;
    sal_.enviar_liberacion(rnti, transaccion());
    olvidar(i);
    return 0;
  }

  int inactivo(uint16_t rnti) {
    const int i = buscar([&](const Conexion &c) { return c.rnti == rnti; });
    if (i < 0 || !tabla_[i].s1) return -1;
    sal_.s1_inactivo(*tabla_[i].s1);
    return 0;
  }

  bool conectado(uint16_t rnti) const {
    return std::any_of(tabla_.begin(), tabla_.end(), [=](const Conexion &c) { return c.estado == Estado::Conectada && c.rnti == rnti; });
  }

 private:
  template <class F> int buscar(F f) const {
    for (int i = 0; i < NB_RRC_MAX_UE; i++)
      if (tabla_[i].estado != Estado::Libre && f(tabla_[i])) return i;
    return -1;
  }

  // Un hueco libre o, si no hay, el de quien más lleva sin mandar el Msg5: que una ristra de Msg3 no cierre la celda
  int hueco() {
    int viejo = -1;
    for (int i = 0; i < NB_RRC_MAX_UE; i++) {
      if (tabla_[i].estado == Estado::Libre) return i;
      if (tabla_[i].estado == Estado::EsperaMsg5 && (viejo < 0 || (int32_t)(tabla_[i].orden - tabla_[viejo].orden) < 0)) viejo = i;
    }
    if (viejo >= 0) olvidar(viejo);
    return viejo;
  }

  int del_mme(uint32_t s1) const {
    return buscar([&](const Conexion &c) { return c.s1 == s1; });
  }

  int enviar(Conexion &c, nb_rrc_nas_t nas) {
    if (sal_.enviar_nas(c.rnti, transaccion(), nas) == 0) return 0;
    sal_.aviso(c.rnti, "NAS de bajada que no se puede mandar", (int)nas.n);
    return -1;
  }

  void olvidar(int i) {
    if (tabla_[i].s1) sal_.s1_perdido(*tabla_[i].s1);
    tabla_[i] = Conexion{};
  }

  // La norma da 0..3; se usan 0..2, como en la versión probada en campo
  uint8_t transaccion() { return tx_ = (tx_ + 1) % 3; }

  nb_rrc_salida_t sal_;
  std::array<Conexion, NB_RRC_MAX_UE> tabla_{};
  uint32_t s1_;
  uint32_t orden_ = 0;
  uint8_t tx_ = 0;
};

}  // namespace nb::rrc
