// nextGeNBIot: enlace S1 con el MME y tabla de sus conexiones (ver nb_s1ap.h). Sin memoria dinámica.
#pragma once
#include "nb_s1ap.h"
#include <algorithm>
#include <array>

namespace nb::s1ap {

enum class Estado : uint8_t { Parado, Conectando, EsperaSetup, Servicio };

struct Conexion {
  nb_s1ap_conexion_t c{};
  bool viva = false;
  bool perdida = false;      // el módem ya no está; falta la orden del MME
  uint32_t orden = 0;
};

class Enlace {
 public:
  explicit Enlace(const nb_s1ap_salida_t &s) : sal_(s) {}

  void arrancar() {
    if (estado_ == Estado::Parado) conectar();
  }

  void asociado(uint16_t flujos, int64_t ahora) {
    if (estado_ != Estado::Conectando) return;
    flujos_ = flujos;
    flujo_ = 0;
    estado_ = Estado::EsperaSetup;
    pedir_setup(ahora);
  }

  void caido(int64_t ahora) {
    if (estado_ == Estado::Parado) return;
    const bool habia = estado_ == Estado::Servicio;
    estado_ = Estado::Parado;               // antes de avisar: lo que llegue desde dentro ya no cuenta
    toca_ = ahora + NB_S1AP_REINTENTO_MS;
    sal_.cerrar();
    if (habia) {
      sal_.servicio(0);
      soltar_todas();
    }
  }

  void setup(bool aceptado, int espera_ms, int64_t ahora) {
    if (estado_ != Estado::EsperaSetup) return;
    if (aceptado) {
      estado_ = Estado::Servicio;
      toca_ = -1;
      sal_.servicio(1);
    } else {
      repetir_ = true;                      // la asociación vale: solo hay que volver a pedirlo
      toca_ = ahora + std::max(espera_ms, 1000);
    }
  }

  int64_t reloj(int64_t ahora) {
    if (toca_ >= 0 && ahora >= toca_) {
      if (estado_ == Estado::Parado) conectar();
      else if (estado_ == Estado::EsperaSetup && repetir_) pedir_setup(ahora);
      else caido(ahora);                    // nadie contesta
    }
    return toca_ < 0 ? -1 : std::max<int64_t>(toca_ - ahora, 0);
  }

  bool en_servicio() const { return estado_ == Estado::Servicio; }

  const nb_s1ap_conexion_t *abrir(uint32_t enb) {
    if (!en_servicio() || buscar(enb)) return nullptr;
    Conexion *x = nullptr;
    for (Conexion &q : tabla_)
      if (!q.viva) { x = &q; break; }
    if (!x)                                 // sale la que más lleva esperando una orden que el MME no manda
      for (Conexion &q : tabla_)
        if (q.perdida && (!x || (int32_t)(q.orden - x->orden) < 0)) x = &q;
    if (!x) return nullptr;
    // El flujo 0 es para lo que no es de ningún módem (TS 36.412 7)
    if (flujos_ > 1) flujo_ = flujo_ + 1 < flujos_ ? flujo_ + 1 : 1;
    *x = {{enb, 0, 0, flujo_}, true, false, ++orden_};
    return &x->c;
  }

  const nb_s1ap_conexion_t *del_mme(uint32_t enb, uint32_t mme) {
    Conexion *x = buscar(enb);
    if (!x || (x->c.hay_mme && x->c.mme != mme)) return nullptr;
    const bool primera = !x->c.hay_mme;
    x->c.mme = mme;
    x->c.hay_mme = 1;
    if (!x->perdida) return &x->c;
    if (primera) sal_.pedir_liberacion(&x->c);   // se perdió antes de saber cómo la llama el MME
    return nullptr;
  }

  const nb_s1ap_conexion_t *del_rrc(uint32_t enb) {
    const Conexion *x = buscar(enb);
    return x && x->c.hay_mme ? &x->c : nullptr;
  }

  const nb_s1ap_conexion_t *por_mme(uint32_t mme) const {
    for (const Conexion &x : tabla_)
      if (x.viva && x.c.hay_mme && x.c.mme == mme) return &x.c;
    return nullptr;
  }

  void perdida(uint32_t enb) {
    Conexion *x = buscar(enb);
    if (!x || x->perdida) return;
    x->perdida = true;
    if (x->c.hay_mme) sal_.pedir_liberacion(&x->c);
  }

  bool cerrar(uint32_t enb, nb_s1ap_conexion_t *era) {
    Conexion *x = buscar(enb);
    if (!x) return false;
    if (era) *era = x->c;
    x->viva = false;
    return true;
  }

  void soltar(uint32_t enb) {
    Conexion *x = buscar(enb);
    if (!x) return;
    x->viva = false;
    if (!x->perdida) sal_.soltar(enb);
  }

  void soltar_todas() {
    for (Conexion &x : tabla_)
      if (x.viva) soltar(x.c.enb);
  }

 private:
  void conectar() {
    estado_ = Estado::Conectando;
    toca_ = -1;                             // el límite lo pone SCTP, que acaba en asociado o caido
    sal_.conectar();
  }

  void pedir_setup(int64_t ahora) {
    repetir_ = false;
    toca_ = ahora + NB_S1AP_ESPERA_SETUP_MS;
    sal_.pedir_setup();
  }

  Conexion *buscar(uint32_t enb) {
    for (Conexion &x : tabla_)
      if (x.viva && x.c.enb == enb) return &x;
    return nullptr;
  }

  nb_s1ap_salida_t sal_;
  Estado estado_ = Estado::Parado;
  bool repetir_ = false;
  int64_t toca_ = -1;
  uint16_t flujos_ = 0, flujo_ = 0;
  uint32_t orden_ = 0;
  std::array<Conexion, NB_S1AP_MAX_CONEXIONES> tabla_{};
};

}  // namespace nb::s1ap
