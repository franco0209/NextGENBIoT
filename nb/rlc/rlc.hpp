// nextGeNBIot: RLC con confirmación (AM, TS 36.322) de SRB1bis, el único canal de un módem conectado con CP-CIoT. Uno por
// conexión; vive dentro del módem en el MAC, así que nace y muere con él. Sin memoria dinámica ni hilos (docs/rlc.md).
//
// Los mensajes por enviar son un flujo de bytes. Una PDU es un tramo del flujo, y un reenvío, un trozo de ese tramo: las
// cabeceras se escriben al salir. En NB-IoT hay un solo proceso HARQ por sentido, así que las PDU llegan en orden y un salto en
// la numeración es una pérdida: se pide al momento, sin t-Reordering.
#pragma once
#include <algorithm>
#include <array>
#include <bitset>
#include <cstdint>
#include <cstring>
#include <span>
#include <utility>

namespace nb::rlc {

using Ms = std::int64_t;
using Bytes = std::span<const std::uint8_t>;

struct Ajustes {
  int sondeo = 500;                                 // t-PollRetransmit, ms
  int cada_pdus = 4, cada_bytes = 0;                // pollPDU y pollByte; 0, sin límite
  int reenvios = 4;                                 // maxRetxThreshold
};

inline constexpr int SDU_MAX = 1600;                // TS 36.323 4.3.1, NB-IoT
inline constexpr int SUBIDA_MAX = 4000;             // un módem no debería pasar de 1600; se admite lo que le cabe (TS 36.306, NB1)
inline constexpr int PDU_MAX = 320;                 // cabe el mayor bloque de subida (2536 bits)
inline constexpr int VENTANA = 512, MODULO = 1024;

// Bits de una cabecera, del más alto al más bajo
class Lector {
 public:
  explicit Lector(Bytes b) : b_(b) {}
  unsigned saca(int n) {
    unsigned x = 0;
    for (; n; n--, bit_++) x = x << 1 | (bit_ / 8 < b_.size() ? b_[bit_ / 8] >> (7 - bit_ % 8) & 1u : 0u);
    return x;
  }
  bool pasado() const { return bit_ > 8 * b_.size(); }
  int bytes() const { return int(bit_ + 7) / 8; }

 private:
  Bytes b_;
  std::size_t bit_ = 0;
};
class Escritor {
 public:
  explicit Escritor(std::uint8_t *p) : p_(p) {}
  void pon(unsigned x, int n) {
    while (n--) {
      if (bit_ % 8 == 0) p_[bit_ / 8] = 0;
      p_[bit_ / 8] |= std::uint8_t((x >> n & 1) << (7 - bit_ % 8));
      bit_++;
    }
  }
  int bytes() const { return (bit_ + 7) / 8; }

 private:
  std::uint8_t *p_;
  int bit_ = 0;
};

class Am {
 public:
  explicit Am(const Ajustes &a) : a_(a) { finales_[n_finales_++] = 0; }

  // Bajada ---------------------------------------------------------------------------------------------------------
  // Un mensaje entero. false si no cabe: no se queda ningún trozo
  bool enviar(Bytes sdu) {
    if (sdu.empty() || sdu.size() > SDU_MAX || escrito_ + Pos(sdu.size()) - base() > FLUJO || n_finales_ - i_final_ == FINALES) return false;
    const std::size_t i = std::size_t(escrito_) % FLUJO, k = std::min(sdu.size(), FLUJO - i);
    std::memcpy(&flujo_[i], sdu.data(), k);
    std::memcpy(&flujo_[0], sdu.data() + k, sdu.size() - k);
    escrito_ += Pos(sdu.size());
    finales_[n_finales_++ % FINALES] = escrito_;
    return true;
  }
  // Datos listos para salir, nuevos o repetidos
  bool datos() const { return repetir_ || (enviado_ < escrito_ && !llena()); }
  bool debe_estado() const { return debe_estado_; }
  bool falta_algo() const { return vr_ < alto_; }                  // y hay que pedirlo: ese estado corre prisa
  // Un mensaje se ha repetido lo que permite maxRetxThreshold: la conexión se da por rota (5.2.1)
  bool agotado() const { return agotado_; }
  int reenvios() const { return reenvios_; }

  // La PDU siguiente: el estado que se deba, lo que haya que repetir o datos nuevos. 0 si no hay o no cabe
  int saca(std::span<std::uint8_t> sitio, Ms ahora) {
    if (debe_estado_)
      if (const int n = estado(sitio)) return n;
    return repetir_ ? repite(sitio, ahora) : nueva(sitio, ahora);
  }
  // Cómo acabó el bloque que llevaba lo sacado desde la última vez. El plazo del sondeo cuenta desde que el módem lo tiene. Si
  // no ha llegado, ni hay que esperar a que lo diga ni cuenta para el límite: ese es para el que oye y no confirma
  void bloque(bool llega, Ms ahora) {
    if (llega) {
      if (sondeo_ >= 0) sondeo_desde_ = ahora;
    } else {
      for (int i = 0; i < n_en_bloque_; i++) {
        const auto &[sn, a, b] = en_bloque_[std::size_t(i)];
        if (sn < confirmado_ || pdu(sn).ok) continue;
        pide(pdu(sn), a, b, false);
        sondeo_ = -1;                                                // irá en la repetición
        sondear_ = true;
      }
      debe_estado_ |= estado_en_bloque_;
    }
    n_en_bloque_ = 0;
    estado_en_bloque_ = false;
  }
  // t-PollRetransmit: nadie ha contestado al sondeo. Se repite la última PDU, que hace contar al módem todo lo que le falte (5.2.2.3)
  void plazos(Ms ahora) {
    if (sondeo_ < 0 || ahora - sondeo_desde_ < a_.sondeo) return;
    sondeo_ = -1;
    sondear_ = true;
    if (datos() || confirmado_ == siguiente_) return;                // lo siguiente que salga llevará el sondeo
    Enviada &p = pdu(pdu(siguiente_ - 1).ok ? confirmado_ : siguiente_ - 1);
    pide(p, 0, p.n);
  }

  // Subida ---------------------------------------------------------------------------------------------------------
  // Una PDU. Los mensajes que completa salen por sube(Bytes), en orden. Devuelve qué tiene de malo, o nullptr
  template <class F> const char *llega(Bytes p, F &&sube) {
    const char *mal = nullptr;
    if (p.size() < 2 || p.size() > PDU_MAX + 64) return "tamaño";
    if (!(p[0] & 0x80)) return llega_estado(p);
    Lector l(p);
    l.saca(1);
    const bool trozo = l.saca(1), sondeo = l.saca(1), a_medias = l.saca(1), sigue_luego = l.saca(1);
    bool otro = l.saca(1);
    const std::int64_t sn = desplegar(int(l.saca(10)), vr_);
    const bool ultimo = !trozo || l.saca(1);
    const int so = trozo ? int(l.saca(15)) : 0;
    std::array<int, 32> finales;                                   // dónde acaba cada mensaje dentro de la PDU
    int n_finales = 0, suma = 0;
    while (otro) {
      otro = l.saca(1);
      const int li = int(l.saca(11));
      if (l.pasado() || !li || n_finales == int(finales.size())) return "longitudes";
      finales[n_finales++] = suma += li;
    }
    const int cab = l.bytes(), n = int(p.size()) - cab;
    if (n <= suma) return "sin datos";
    if (so + n > PDU_MAX) return "tamaño";
    Hueco &h = huecos_[std::size_t(sn) % HUECOS];
    if (sn >= vr_ && sn < vr_ + HUECOS) {
      if (h.fin && (so + n > h.fin || (ultimo && so + n != h.fin))) return "trozo que no cuadra";
      if (ultimo && h.hasta > so + n) return "trozo que no cuadra";
    }
    if (sondeo) debe_estado_ = true;
    if (sn < vr_ || sn >= vr_ + VENTANA) return nullptr;             // repetida
    if (sn > alto_) debe_estado_ = true;                             // falta alguna antes
    alto_ = std::max(alto_, std::min(sn + 1, vr_ + HUECOS));
    if (sn >= vr_ + HUECOS) return nullptr;                          // no hay dónde guardarla: volverá a pedirse

    std::copy_n(p.begin() + cab, n, h.datos.begin() + so);
    for (int i = 0; i < n; i++) h.hay.set(std::size_t(so + i));
    h.hasta = std::max(h.hasta, so + n);
    if (ultimo) h.fin = so + n;
    if (!a_medias) h.corta.set(std::size_t(so));
    for (int i = 0; i < n_finales; i++) h.corta.set(std::size_t(so + finales[std::size_t(i)]));
    if (!sigue_luego) h.corta.set(std::size_t(so + n));
    for (Hueco *x = &huecos_[std::size_t(vr_) % HUECOS]; x->completa(); x = &huecos_[std::size_t(vr_) % HUECOS]) {
      if (!monta(*x, sube)) mal = "mensaje demasiado largo";
      x->vacia();
      vr_++;
    }
    return mal;
  }

 private:
  using Pos = std::int64_t;                                          // en el flujo, desde el principio de la conexión
  static constexpr int FLUJO = 32768, FINALES = 256;
  static constexpr int HUECOS = 32;                                  // PDU de subida que se guardan a la espera de otra anterior

  struct Enviada {
    Pos ini;
    std::int16_t n, a, b;                                            // bytes, y el trozo [a, b) que hay que repetir
    std::uint8_t veces;                                              // las que se ha pedido
    bool ok, falta;                                                  // confirmada; en el estado que se lee, pedida
  };
  struct EnBloque { std::int64_t sn; int a, b; };
  struct Hueco {
    std::array<std::uint8_t, PDU_MAX> datos;
    std::bitset<PDU_MAX> hay;
    std::bitset<PDU_MAX + 1> corta;                                  // aquí acaba un mensaje y empieza otro
    int hasta = 0, fin = 0;                                          // lo más lejos que ha llegado, y su tamaño cuando se sabe
    bool completa() const { return fin && int(hay.count()) == fin; }
    void vacia() { hay.reset(); corta.reset(); hasta = fin = 0; }
  };

  // Por dentro los números de secuencia no dan la vuelta; en el aire van módulo 1024
  static std::int64_t desplegar(int sn, std::int64_t cerca) {
    return cerca + ((sn - cerca) % MODULO + MODULO + VENTANA) % MODULO - VENTANA;
  }
  Enviada &pdu(std::int64_t sn) { return enviadas_[std::size_t(sn) % VENTANA]; }
  const Enviada &pdu(std::int64_t sn) const { return enviadas_[std::size_t(sn) % VENTANA]; }
  bool llena() const { return siguiente_ - confirmado_ >= VENTANA; }
  Pos base() const { return confirmado_ == siguiente_ ? enviado_ : pdu(confirmado_).ini; }

  // El primer final de mensaje en a o después; el último es siempre escrito_
  int final_desde(Pos a) const {
    int i = i_final_, j = n_finales_;
    while (i < j) {
      const int m = i + (j - i) / 2;
      if (finales_[m % FINALES] < a) i = m + 1;
      else j = m;
    }
    return i;
  }
  bool es_final(Pos x) const {
    const int i = final_desde(x);
    return i < n_finales_ && finales_[i % FINALES] == x;
  }
  static int cabecera(bool trozo, int li) { return (trozo ? 4 : 2) + (3 * li + 1) / 2; }

  // Cuántos bytes de [a, b) caben con su cabecera. Cada mensaje que acaba dentro, y no al final, pide una longitud
  int caben(Pos a, Pos b, int sitio, bool trozo) const {
    Pos q = a;
    for (int li = 0, i = final_desde(a + 1);; li++, i++) {
      const Pos libre = sitio - cabecera(trozo, li) - (q - a);
      if (libre <= 0) return int(q - a);
      const Pos c = std::min(b, finales_[i % FINALES]);
      if (c == b || c - q >= libre) return int(q - a + std::min(libre, c - q));
      q = c;
    }
  }

  int escribe(std::span<std::uint8_t> sitio, std::int64_t sn, int a, int n, bool trozo, bool sondeo, Ms ahora) {
    const Enviada &p = pdu(sn);
    const Pos ini = p.ini + a, fin = ini + n;
    Escritor w(sitio.data());
    w.pon(1, 1);
    w.pon(trozo, 1);
    w.pon(sondeo, 1);
    w.pon(!es_final(ini), 1);
    w.pon(!es_final(fin), 1);
    int i = final_desde(ini + 1);
    Pos q = ini;
    const auto dentro = [&] { return finales_[i % FINALES] < fin; };
    w.pon(dentro(), 1);
    w.pon(unsigned(sn % MODULO), 10);
    if (trozo) {
      w.pon(a + n == p.n, 1);
      w.pon(unsigned(a), 15);
    }
    while (dentro()) {
      const Pos c = finales_[i++ % FINALES];
      w.pon(dentro(), 1);
      w.pon(unsigned(c - q), 11);
      q = c;
    }
    std::uint8_t *d = &sitio[std::size_t(w.bytes())];
    const std::size_t x = std::size_t(ini) % FLUJO, k = std::min(std::size_t(n), FLUJO - x);
    std::memcpy(d, &flujo_[x], k);
    std::memcpy(d + k, &flujo_[0], std::size_t(n) - k);
    if (sondeo) {
      sondeo_ = siguiente_ - 1;
      sondeo_desde_ = ahora;
      sondear_ = false;
      pdus_ = bytes_ = 0;
    }
    if (n_en_bloque_ < int(en_bloque_.size())) en_bloque_[std::size_t(n_en_bloque_++)] = {sn, a, a + n};
    return w.bytes() + n;
  }

  int nueva(std::span<std::uint8_t> sitio, Ms ahora) {
    if (enviado_ == escrito_ || llena()) return 0;
    const int n = caben(enviado_, std::min(escrito_, enviado_ + PDU_MAX), int(sitio.size()), false);
    if (n <= 0) return 0;
    const std::int64_t sn = siguiente_++;
    pdu(sn) = {.ini = enviado_, .n = std::int16_t(n), .a = 0, .b = 0, .veces = 0, .ok = false, .falta = false};
    enviado_ += n;
    pdus_++;
    bytes_ += n;
    const bool sondeo = sondear_ || enviado_ == escrito_ || llena() || (a_.cada_pdus && pdus_ >= a_.cada_pdus) ||
                        (a_.cada_bytes && bytes_ >= a_.cada_bytes);  // 5.2.2.1
    return escribe(sitio, sn, 0, n, false, sondeo, ahora);
  }

  int repite(std::span<std::uint8_t> sitio, Ms ahora) {
    std::int64_t sn = confirmado_;
    while (pdu(sn).a == pdu(sn).b) sn++;
    Enviada &p = pdu(sn);
    const int a = p.a;
    bool trozo = a > 0 || p.b < p.n;
    int n = caben(p.ini + a, p.ini + p.b, int(sitio.size()), trozo);
    if (!trozo && n < p.n) trozo = true, n = caben(p.ini, p.ini + p.b, int(sitio.size()), true);
    if (n <= 0) return 0;
    p.a = std::int16_t(a + n);
    if (p.a == p.b) p.a = p.b = 0, repetir_--;
    reenvios_++;
    return escribe(sitio, sn, a, n, trozo, sondear_ || (!repetir_ && (enviado_ == escrito_ || llena())), ahora);
  }

  // Hay que repetir [a, b) de una PDU: se junta con lo que ya tuviera pendiente
  void pide(Enviada &p, int a, int b, bool cuenta = true) {
    if (p.a == p.b) {
      repetir_++;
      p.a = std::int16_t(a);
      p.b = std::int16_t(b);
      if (cuenta && p.veces < 255 && ++p.veces > a_.reenvios) agotado_ = true;
    } else {
      p.a = std::int16_t(std::min<int>(p.a, a));
      p.b = std::int16_t(std::max<int>(p.b, b));
    }
  }

  // El estado del módem (6.2.1.6). Se comprueba entero antes de hacerle caso
  const char *llega_estado(Bytes p) {
    const auto cada_falta = [&](auto &&f) -> const char * {
      Lector l(p);
      if (l.saca(4)) return "control desconocido";
      const std::int64_t ack = confirmado_ + ((int(l.saca(10)) - confirmado_) % MODULO + MODULO) % MODULO;
      if (ack > siguiente_) return "confirma lo que no se ha enviado";
      bool otro = l.saca(1);
      while (otro) {
        const std::int64_t sn = confirmado_ + ((int(l.saca(10)) - confirmado_) % MODULO + MODULO) % MODULO;
        otro = l.saca(1);
        const bool trozo = l.saca(1);
        const int a = trozo ? int(l.saca(15)) : 0, b = trozo ? int(l.saca(15)) : 0x7FFF;
        if (l.pasado()) return "estado cortado";
        if (sn >= ack) return "pide lo que no se ha enviado";
        if (a > b || a >= pdu(sn).n) return "pide un trozo que no existe";
        f(pdu(sn), a, std::min<int>(b + 1, pdu(sn).n));
      }
      ack_ = ack;
      return nullptr;
    };
    if (const char *mal = cada_falta([](Enviada &, int, int) {})) return mal;
    if (sondeo_ < ack_) sondeo_ = -1;                                // contestado, para bien o para mal
    cada_falta([this](Enviada &x, int a, int b) {
      if (x.ok) return;
      x.falta = true;
      pide(x, a, b);
    });
    for (std::int64_t sn = confirmado_; sn < ack_; sn++) {
      Enviada &x = pdu(sn);
      if (!std::exchange(x.falta, false)) {
        x.ok = true;
        if (x.a != x.b) x.a = x.b = 0, repetir_--;
      }
    }
    while (confirmado_ < ack_ && pdu(confirmado_).ok) confirmado_++;
    while (finales_[i_final_ % FINALES] < base()) i_final_++;
    if (i_final_ >= FINALES) i_final_ -= FINALES, n_finales_ -= FINALES;
    return nullptr;
  }

  int estado(std::span<std::uint8_t> sitio) {
    if (sitio.size() < 2) return 0;
    struct Falta { std::int64_t sn; bool trozo; int a, b; };
    std::array<Falta, 64> faltan;
    int n = 0;
    std::int64_t ack = alto_;
    // Si no caben todas, el estado solo habla de las que caben (5.2.3)
    int bits = 15;
    const auto anade = [&](Falta f) {
      const int mas = f.trozo ? 42 : 12;
      if (n == int(faltan.size()) || bits + mas > 8 * int(sitio.size())) return false;
      bits += mas;
      faltan[std::size_t(n++)] = f;
      return true;
    };
    for (std::int64_t sn = vr_; sn < ack; sn++) {
      const Hueco &h = huecos_[std::size_t(sn) % HUECOS];
      const int antes = n, bits_antes = bits;
      bool cabe = true;
      if (!h.hasta) cabe = anade({sn, false, 0, 0});
      else {
        for (int a = 0; a < h.hasta && cabe;) {
          if (h.hay[std::size_t(a)]) { a++; continue; }
          int b = a;
          while (!h.hay[std::size_t(b)]) b++;
          cabe = anade({sn, true, a, b - 1});
          a = b;
        }
        if (cabe && !h.fin) cabe = anade({sn, true, h.hasta, 0x7FFF});
      }
      if (!cabe) ack = sn, n = antes, bits = bits_antes;
    }
    Escritor w(sitio.data());
    w.pon(0, 4);
    w.pon(unsigned(ack % MODULO), 10);
    w.pon(n > 0, 1);
    for (int i = 0; i < n; i++) {
      const Falta &f = faltan[std::size_t(i)];
      w.pon(unsigned(f.sn % MODULO), 10);
      w.pon(i + 1 < n, 1);
      w.pon(f.trozo, 1);
      if (f.trozo) w.pon(unsigned(f.a), 15), w.pon(unsigned(f.b), 15);
    }
    debe_estado_ = false;
    estado_en_bloque_ = true;
    return w.bytes();
  }

  // false si un mensaje no cabe: se pierde ese, y el siguiente empieza bien
  template <class F> bool monta(const Hueco &h, F &&sube) {
    bool cabe = true;
    if (h.corta[0]) entero_ = true, montado_ = 0;                    // si quedaba uno a medias, no va a acabar
    for (int a = 0, b = 1; b <= h.fin; b++) {
      const bool corta = h.corta[std::size_t(b)];
      if (!corta && b < h.fin) continue;
      if (entero_ && montado_ + b - a > SUBIDA_MAX) entero_ = cabe = false;
      if (entero_) std::copy(h.datos.begin() + a, h.datos.begin() + b, montando_.begin() + montado_), montado_ += b - a;
      a = b;
      if (!corta) continue;
      if (entero_) sube(Bytes(montando_.data(), std::size_t(montado_)));
      entero_ = true;
      montado_ = 0;
    }
    return cabe;
  }

  Ajustes a_;
  // Bajada
  Pos escrito_ = 0, enviado_ = 0;
  int i_final_ = 0, n_finales_ = 0;
  std::int64_t confirmado_ = 0, siguiente_ = 0, ack_ = 0;            // VT(A) y VT(S)
  int repetir_ = 0;                                                  // PDU con algo pendiente de repetir
  std::int64_t sondeo_ = -1;                                         // POLL_SN, mientras corre t-PollRetransmit
  Ms sondeo_desde_ = 0;
  bool sondear_ = false, agotado_ = false;
  int pdus_ = 0, bytes_ = 0, reenvios_ = 0;                          // desde el último sondeo; en total
  std::array<EnBloque, 4> en_bloque_;
  int n_en_bloque_ = 0;
  bool estado_en_bloque_ = false;
  // Subida
  std::int64_t vr_ = 0, alto_ = 0;                                   // VR(R) y VR(H)
  bool debe_estado_ = false;
  bool entero_ = false;                                              // del mensaje que se monta se tiene desde el principio
  int montado_ = 0;
  std::array<Hueco, HUECOS> huecos_;
  std::array<Pos, FINALES> finales_;
  std::array<Enviada, VENTANA> enviadas_;
  std::array<std::uint8_t, SUBIDA_MAX> montando_;
  std::array<std::uint8_t, FLUJO> flujo_;
};

}  // namespace nb::rlc
