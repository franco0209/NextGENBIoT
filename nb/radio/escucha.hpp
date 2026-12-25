// nextGeNBIot, núcleo propio: qué NPUSCH se escucha en cada subtrama y con qué receptor.
#pragma once
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include "nb_radio.h"
#include "nb_ul.h"
#include "nprach.h"

namespace nb::radio {

class Escucha {
 public:
  void configurar(const nb_radio_config_t &c, int muestras) {
    c_ = c;
    n_ = muestras;
    bloques_ = {};
    nb_ul_muestreo(muestras);
  }

  // Una sola escucha a la vez: la última orden sustituye a la anterior. Se empieza en la subtrama siguiente
  void conceder(const nb_mac_subida_t &s) {
    s_ = s;
    activa_ = empieza_ = true;
    msg3_ = !s.ack && s.bytes == BYTES_MSG3;
  }

  // Subtrama t (0..10239); anillo, las últimas diez. decir(nivel, formato, ...): una línea del registro
  template <class F>
  void subtrama(const std::int16_t *anillo, int t, const nb_nprach_t &nprach, nb_radio_recibido_t &r, F &&decir) {
    if (c_.volcado) volcar(anillo, t);
    const int fase = t % nprach.periodo;
    if (fase >= nprach.inicio && fase < nprach.inicio + NPRACH_SUBTRAMAS && !fuera_del(nprach)) return;
    if (!activa_) return;

    const auto *iq = anillo + 2 * n_ * (t % 10);
    if (empieza_) {
      decir(NB_RADIO_INFO, "[NPUSCH] escucha fr %d sf %d: formato %d%s, RNTI %x, tono %d", t / 10, t % 10, s_.ack + 1,
            msg3_ ? " (Msg3)" : "", s_.rnti, s_.ack ? s_.dci.ack % 4 : s_.dci.tono);
      empezar();
    }
    const bool fin = nuevo_ && nb_ul_subtrama(iq, t / 10, t % 10, &res_);
    if (fin) {
      nuevo_ = false;
      if (!s_.ack) {
        r.medido = 1;
        r.bien = res_.recibido;
        r.snr_db = res_.snr_db;
        r.rnti_medido = s_.rnti;
      }
      decir(NB_RADIO_INFO, "[NPUSCH] formato %d %s: SNR %.1f dB, CFO %.0f Hz, TBS %d bits, envio %d", s_.ack + 1,
            !s_.ack ? (res_.recibido ? "recibido" : "perdido") : !res_.recibido ? "sin senal" : res_.ack ? "ACK" : "NACK",
            double(res_.snr_db), double(res_.cfo_hz), s_.ack ? 0 : s_.bytes * 8, envio_);
    }
    if (!c_.heredado) {
      if (fin) {
        entregar(r, decir);
        activa_ = false;
      }
      return;
    }

    // Con el receptor heredado: los ACK son suyos; un bloque vale si lo consigue cualquiera de los dos
    const nb_radio_heredado_t &h = *c_.heredado;
    h.subtrama(iq, t / 10, t % 10);
    const int x = h.resultado(s_.ack + 1, bloque_, s_.bytes);
    if (s_.ack && x) ack(r, x == 1);
    else if (x) bloque(r, bloque_);
    activa_ = h.activo();
    if (fin && !s_.ack) {
      viejos_ += x == 1;
      nuevos_ += res_.recibido;
      decir(NB_RADIO_INFO, "[NPUSCH] comparacion: nuevo %s, heredado %s; recibidos hasta ahora: nuevo %d, heredado %d",
            res_.recibido ? "si" : "no", x == 1 ? "si" : "no", nuevos_, viejos_);
      if (res_.recibido && x != 1) {
        entregar(r, decir);
        activa_ = false;
      }
    }
  }

 private:
  static constexpr int BYTES_MSG3 = 11, NPRACH_SUBTRAMAS = 12;   // dos repeticiones de 5,6 ms

  bool fuera_del(const nb_nprach_t &nprach) const {
    return c_.ul_en_nprach && activa_ && !s_.ack && s_.dci.tono < 12 && !nb_nprach_en_tono(&nprach, s_.dci.tono);
  }

  void empezar() {
    static constexpr int N_RU[8] = {1, 2, 3, 4, 5, 6, 8, 10};
    empieza_ = false;
    if (c_.heredado && s_.ack)                 // la DCI de un ACK es la de los datos de bajada: de ella solo vale el recurso
      c_.heredado->empezar(2, 0, 0, 0, 0, s_.dci.ack, 0, s_.rnti, BYTES_ACK);
    else if (c_.heredado)
      c_.heredado->empezar(1, msg3_, s_.dci.mcs, s_.dci.recurso, s_.dci.rep, s_.dci.tono, 0, s_.rnti, s_.bytes);
    nuevo_ = c_.nuevo;
    if (!nuevo_) return;
    nb_ul_concesion_t g{};
    g.formato = s_.ack + 1;
    g.rnti = s_.rnti;
    g.pci = c_.pci;
    g.n_ru = g.rep = g.qm = 1;
    envio_ = 1;
    if (s_.ack) {
      g.tono = s_.dci.ack % 4;                 // TS 36.213, tabla 16.4.2-2, con 15 kHz
    } else {
      const int mcs = s_.dci.mcs;
      g.tono = s_.dci.tono;
      g.rep = 1 << (s_.dci.rep & 7);
      // Msg3: TS 36.213, tabla 16.3.3-1. Con un tono, los MCS 0 y 1 son BPSK (16.5.1.2)
      g.n_ru = msg3_ ? (mcs == 0 ? 4 : mcs == 1 ? 3 : 1) : N_RU[s_.dci.recurso & 7];
      g.qm = mcs < (msg3_ ? 1 : 2) ? 1 : 2;
      g.tbs = s_.bytes * 8;
      Bloque &b = bloques_[s_.rnti % bloques_.size()];
      g.retransmision = !msg3_ && s_.dci.ndi == b.ndi && g.tbs == b.tbs;
      envio_ = g.retransmision ? b.envios + 1 : 1;
      b = {msg3_ ? 0 : s_.dci.ndi, g.tbs, envio_};   // tras un Msg3 el MAC cuenta desde NDI 0
    }
    nb_ul_empezar(&g);
  }

  void ack(nb_radio_recibido_t &r, bool si) const {
    r.hay_ack = 1;
    r.ack = si;
    r.rnti_ack = s_.rnti;
  }
  void bloque(nb_radio_recibido_t &r, const std::uint8_t *b) const {
    r.bloque = b;
    r.bytes = s_.bytes;
    r.rnti_bloque = s_.rnti;
  }
  template <class F>
  void entregar(nb_radio_recibido_t &r, F &&decir) {
    if (s_.ack) return ack(r, res_.recibido && res_.ack);
    if (res_.recibido) bloque(r, res_.bloque);
    decir(NB_RADIO_SALIDA, res_.recibido ? " NPUSCH OK" : " NPUSCH NOT OK");   // lo busca el análisis de sesiones de Narrowcast-NB
  }

  // I/Q de subida: 4 subtramas antes de cada escucha, la escucha y 12 después
  void volcar(const std::int16_t *anillo, int t) {
    if (!f_ && !(f_ = std::fopen(c_.volcado, "wb"))) return;
    const int primera = activa_ && !antes_ && despues_ == 0 ? -4 : 0;
    if (activa_) despues_ = 12;
    if ((activa_ || despues_ > 0) && volcadas_ < c_.volcado_max) {
      for (int k = primera; k <= 0; k++, volcadas_++) {
        const int a = (t + k + 10240) % 10240;
        const std::int32_t cabecera[4] = {0x4e42554c, a, activa_ && k == 0, s_.rnti};
        std::fwrite(cabecera, sizeof cabecera, 1, f_);
        std::fwrite(anillo + 2 * n_ * (a % 10), 4, std::size_t(n_), f_);
      }
      if (!activa_ && --despues_ == 0) std::fflush(f_);
    }
    antes_ = activa_;
  }

  static constexpr int BYTES_ACK = 16;         // lo que el receptor heredado espera en un formato 2
  nb_radio_config_t c_{};
  int n_ = 0;
  nb_mac_subida_t s_{};                        // la escucha en curso, o la última
  bool activa_ = false, empieza_ = false, msg3_ = false, nuevo_ = false;
  struct Bloque { int ndi = -1, tbs = 0, envios = 0; };
  std::array<Bloque, 64> bloques_{};           // el último de cada módem: entre dos envíos del mismo se oye a los demás (O48)
  int envio_ = 0, nuevos_ = 0, viejos_ = 0;
  nb_ul_resultado_t res_{};
  std::uint8_t bloque_[400]{};
  std::FILE *f_ = nullptr;
  bool antes_ = false;
  int despues_ = 0, volcadas_ = 0;
};

}  // namespace nb::radio
