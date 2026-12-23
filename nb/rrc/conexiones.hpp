// nextGeNBIot: tabla de conexiones RRC de NB-IoT y lo que se hace con cada evento (ver nb_rrc.h). Sin memoria dinámica.
//
//   Libre --Msg3--> EsperaMsg5 --Msg5--> Conectada --orden del MME--> Libre
//
// Un Msg3 con el RNTI o la identidad de una conexión que ya existe empieza otra: nada de la anterior pasa a la nueva.
#pragma once
#include "nb_rrc.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <cstring>
#include <optional>
#include <span>

namespace nb::rrc {

enum class Estado : uint8_t { Libre, EsperaMsg5, Conectada };

struct Conexion {
  uint16_t rnti = 0;
  nb_rrc_identidad_t identidad{};
  uint8_t causa = 0;
  std::optional<uint16_t> id_inicial;  // desde el Initial UE Message
  std::optional<uint32_t> s1;          // desde el primer mensaje del MME
  std::array<uint8_t, NB_RRC_MAX_PORTADORES> tuneles{};
  int n_tuneles = 0;
  uint32_t orden = 0;                  // para echar a la que más lleva esperando el Msg5
};

inline bool misma(const nb_rrc_identidad_t &a, const nb_rrc_identidad_t &b) {
  if (a.tipo != b.tipo) return false;
  return a.tipo == NB_RRC_ID_S_TMSI ? a.mmec == b.mmec && a.m_tmsi == b.m_tmsi : a.aleatoria == b.aleatoria;
}

class Conexiones {
 public:
  explicit Conexiones(const nb_rrc_salida_t &s) : sal_(s) {}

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
    publicar(i, Estado::EsperaMsg5);
    transaccion();                       // la del Msg4, que siempre lleva 0: así los demás mensajes siguen su cuenta
    sal_.abrir_srb(rnti);
    return 0;
  }

  int subida(uint16_t rnti, const nb_rrc_ul_t &m) {
    const int i = buscar([&](const Conexion &c) { return c.rnti == rnti; });
    if (i < 0) { sal_.aviso(rnti, "UL-DCCH-NB sin conexión", m.original); return -1; }
    Conexion &c = tabla_[i];
    const Estado e = estado(i);

    if (m.tipo == NB_RRC_UL_SETUP_COMPLETE && e == Estado::EsperaMsg5) {
      if (++id_inicial_ == 0xFFFF) id_inicial_ = 0;    // 0xFFFF es «ninguno» en S1AP
      c.id_inicial = id_inicial_;
      publicar(i, Estado::Conectada);
      const nb_rrc_inicial_t ini{id_inicial_, rnti, c.causa, c.identidad, m.mme, m.nas};
      sal_.s1_inicial(&ini);
      return 0;
    }
    if (m.tipo == NB_RRC_UL_NAS && e == Estado::Conectada) {
      // Sin ningún mensaje del MME todavía no hay a quién decirle de qué conexión es
      if (!c.s1) { sal_.aviso(rnti, "NAS de subida antes de que conteste el MME", (int)m.nas.n); return -1; }
      sal_.s1_nas(*c.s1, m.nas);
      return 0;
    }
    // Ni seguridad AS, ni reconfiguración, ni capacidades: con CP-CIoT nadie las ha pedido
    sal_.aviso(rnti, "UL-DCCH-NB descartado: no toca ahora", m.original);
    return -1;
  }

  int bajada_nas(uint16_t id_inicial, uint32_t s1, nb_rrc_nas_t nas) {
    const int i = del_mme(id_inicial, s1);
    if (i < 0) { sal_.s1_nas_no_entregado(s1, nas); return -1; }
    return enviar(tabla_[i], nas);
  }

  int contexto_inicial(uint16_t id_inicial, uint32_t s1, std::span<const nb_rrc_portador_t> pide) {
    const int i = del_mme(id_inicial, s1);
    if (i < 0) { sal_.aviso(0, "Initial Context Setup de una conexión que no existe", (int)s1); return -1; }
    Conexion &c = tabla_[i];
    if (pide.size() > (size_t)NB_RRC_MAX_PORTADORES) {
      sal_.aviso(c.rnti, "Initial Context Setup con demasiados portadores", (int)pide.size());
      pide = pide.first(NB_RRC_MAX_PORTADORES);
    }
    // Si el MME lo repite, sobran los de antes que ya no pide. Los que vuelve a pedir no se borran: GTP-U crea al momento
    // pero borra por mensaje, y el borrado llegaría después y se llevaría el nuevo
    const auto fin = std::remove_if(c.tuneles.begin(), c.tuneles.begin() + c.n_tuneles, [&](uint8_t id) {
      return std::any_of(pide.begin(), pide.end(), [&](const nb_rrc_portador_t &q) { return q.id == id; });
    });
    c.n_tuneles = (int)(fin - c.tuneles.begin());
    borrar_tuneles(c);
    std::array<nb_rrc_portador_t, NB_RRC_MAX_PORTADORES> p{};
    std::copy(pide.begin(), pide.end(), p.begin());
    int n = 0;
    if (!pide.empty()) n = std::clamp(sal_.crear_tuneles(c.rnti, p.data(), (int)pide.size()), 0, (int)pide.size());
    for (int k = 0; k < n; k++) c.tuneles[k] = p[k].id;
    c.n_tuneles = n;
    for (const nb_rrc_portador_t &q : pide)
      if (q.nas.p && q.nas.n) enviar(c, q.nas);
    sal_.s1_contexto_hecho(s1, p.data(), n);
    return 0;
  }

  int liberar(uint32_t s1) {
    const int i = buscar([&](const Conexion &c) { return c.s1 == s1; });
    if (i < 0) {                         // ya no está: para el MME, liberada
      sal_.aviso(0, "orden de liberar una conexión que no existe", (int)s1);
      sal_.s1_liberado(s1);
      return -1;
    }
    sal_.enviar_liberacion(tabla_[i].rnti, transaccion());
    olvidar(i);
    sal_.s1_liberado(s1);
    return 0;
  }

  int perdido(uint16_t rnti) {
    const int i = buscar([&](const Conexion &c) { return c.rnti == rnti; });
    if (i < 0) return -1;
    if (tabla_[i].s1) {                  // la cierra el MME, con su orden de liberar
      sal_.s1_perdido(*tabla_[i].s1);
      return 0;
    }
    sal_.enviar_liberacion(rnti, transaccion());
    olvidar(i);
    return 0;
  }

  bool conectado(uint16_t rnti) const {
    const uint32_t v = (uint32_t)Estado::Conectada << 16 | rnti;
    return std::any_of(visible_.begin(), visible_.end(), [&](const auto &x) { return x.load(std::memory_order_relaxed) == v; });
  }

 private:
  // Estado y RNTI de cada hueco en una sola palabra: es lo único que leen otros hilos
  Estado estado(int i) const { return Estado(visible_[i].load(std::memory_order_relaxed) >> 16); }
  void publicar(int i, Estado e) { visible_[i].store((uint32_t)e << 16 | tabla_[i].rnti, std::memory_order_relaxed); }

  template <class F> int buscar(F f) const {
    for (int i = 0; i < NB_RRC_MAX_UE; i++)
      if (estado(i) != Estado::Libre && f(tabla_[i])) return i;
    return -1;
  }

  // Un hueco libre o, si no hay, el de quien más lleva sin mandar el Msg5: que una ristra de Msg3 no cierre la celda
  int hueco() {
    int viejo = -1;
    for (int i = 0; i < NB_RRC_MAX_UE; i++) {
      if (estado(i) == Estado::Libre) return i;
      if (estado(i) == Estado::EsperaMsg5 && (viejo < 0 || (int32_t)(tabla_[i].orden - tabla_[viejo].orden) < 0)) viejo = i;
    }
    if (viejo >= 0) olvidar(viejo);
    return viejo;
  }

  // La conexión de un mensaje del MME. El id inicial solo vale mientras no se conoce el s1: después, lo que llegue con el
  // s1 de una conexión que ya acabó no es de la nueva
  int del_mme(uint16_t id_inicial, uint32_t s1) {
    int i = buscar([&](const Conexion &c) { return c.s1 == s1; });
    if (i < 0) i = buscar([&](const Conexion &c) { return !c.s1 && c.id_inicial == id_inicial; });
    if (i >= 0) tabla_[i].s1 = s1;
    return i;
  }

  int enviar(Conexion &c, nb_rrc_nas_t nas) {
    if (sal_.enviar_nas(c.rnti, transaccion(), nas) == 0) return 0;
    sal_.aviso(c.rnti, "NAS de bajada que no se puede mandar", (int)nas.n);
    return -1;
  }

  void borrar_tuneles(Conexion &c) {
    if (c.n_tuneles) sal_.borrar_tuneles(c.rnti, c.tuneles.data(), c.n_tuneles);
    c.n_tuneles = 0;
  }

  void olvidar(int i) {
    borrar_tuneles(tabla_[i]);
    tabla_[i] = Conexion{};
    publicar(i, Estado::Libre);
  }

  // La norma da 0..3; se usan 0..2, como en la versión probada en campo
  uint8_t transaccion() { return tx_ = (tx_ + 1) % 3; }

  nb_rrc_salida_t sal_;
  std::array<Conexion, NB_RRC_MAX_UE> tabla_{};
  std::array<std::atomic<uint32_t>, NB_RRC_MAX_UE> visible_{};
  uint16_t id_inicial_ = 0;
  uint32_t orden_ = 0;
  uint8_t tx_ = 0;
};

}  // namespace nb::rrc
