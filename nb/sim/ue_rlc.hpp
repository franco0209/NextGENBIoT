// nextGeNBIot: RLC con confirmación (AM) del UE simulado, para cuando hay canal y se pierden bloques (docs/ue-simulado.md).
// Escrito desde TS 36.322, con lo que cambia en NB-IoT: un solo proceso HARQ y t-Reordering 0, así que un hueco en la
// numeración es una pérdida. No concatena mensajes en una PDU; sí entiende las concatenadas y las resegmentadas.
#pragma once
#include <algorithm>
#include <cstdint>
#include <deque>
#include <map>
#include <iterator>
#include <optional>
#include <set>
#include <utility>
#include <vector>

namespace nb::sim {

class rlc_am {
 public:
  using bytes = std::vector<uint8_t>;
  // Los que da el eNB en el RRCConnectionSetup-NB: t-PollRetransmit 250 ms y maxRetxThreshold 8
  static constexpr long SONDEO = 250;
  static constexpr int INTENTOS = 8;

  explicit rlc_am(int intentos = INTENTOS) : intentos_(intentos) {}

  struct recibido {
    std::vector<bytes> sdus;                                        // mensajes completos, en orden
    std::vector<int> confirmados;                                   // etiqueta de los mensajes que el otro lado ya tiene
    bool mal = false, repetida = false, estado = false;
  };

  void enviar(bytes sdu, int etiqueta) { cola_.push_back({std::move(sdu), 0, etiqueta}); }
  void vaciar() { cola_.clear(); repetir_.clear(); tx_.clear(); sondeo_ = -1; }   // la conexión se acaba: solo queda el estado que deba
  bool debe_estado() const { return debe_estado_; }
  bool agotado() const { return agotado_; }                         // el máximo de reenvíos: la conexión se da por rota
  int reenvios() const { return reenvios_; }
  // Lo que falta por mandar, con cabeceras: para el informe de búfer
  size_t pendiente() const {
    size_t n = 0;
    for (const auto &r : repetir_) n += r.hasta - r.desde + 4;
    for (const auto &s : cola_) n += s.datos.size() - s.van + 2;
    return n;
  }

  // PDU de estado (6.2.1.6), si se debe y cabe en sitio bytes. Si no caben todas las que faltan, habla solo de las primeras (5.2.3)
  std::optional<bytes> estado(size_t sitio) {
    if (!debe_estado_) return std::nullopt;
    struct nack { int sn; bool tramo; size_t a, b; };
    std::vector<nack> faltan;
    for (int sn = vr_; sn < alto_; sn++) {
      const auto i = rx_.find(sn);
      if (i == rx_.end()) { faltan.push_back({sn, false, 0, 0}); continue; }
      const parte &p = i->second;
      if (p.completa()) continue;
      for (size_t a = 0; a < p.hay.size();) {
        if (p.hay[a]) { a++; continue; }
        size_t b = a;
        while (b < p.hay.size() && !p.hay[b]) b++;
        faltan.push_back({sn, true, a, b - 1});
        a = b;
      }
      if (!p.final) faltan.push_back({sn, true, p.hay.size(), 0x7fff});
    }
    int ack = alto_;
    const auto bits = [&] { size_t n = 15; for (const nack &f : faltan) n += f.tramo ? 42 : 12; return n; };
    while (!faltan.empty() && bits() > 8 * sitio) {
      ack = faltan.back().sn;
      while (!faltan.empty() && faltan.back().sn == ack) faltan.pop_back();
    }
    escritor w;
    w.bits(0, 4);
    w.bits(unsigned(ack % 1024), 10);
    w.bits(!faltan.empty(), 1);
    for (size_t k = 0; k < faltan.size(); k++) {
      w.bits(unsigned(faltan[k].sn % 1024), 10);
      w.bits(k + 1 < faltan.size(), 1);
      w.bits(faltan[k].tramo, 1);
      if (faltan[k].tramo) { w.bits(unsigned(faltan[k].a), 15); w.bits(unsigned(faltan[k].b), 15); }
    }
    if (w.v.size() > sitio) return std::nullopt;
    debe_estado_ = false;
    return w.v;
  }

  // La siguiente PDU de datos en sitio bytes: primero los reenvíos, partidos si no caben (6.2.1.4 y 6.2.1.5)
  std::optional<bytes> datos(size_t sitio, long ahora) {
    if (!repetir_.empty()) {
      tramo &r = repetir_.front();
      const auto i = tx_.find(r.sn);
      const pdu &p = i->second;
      const bool entera = r.desde == 0 && r.hasta == p.datos.size() && p.datos.size() + 2 <= sitio;
      if (!entera && sitio < 5) return std::nullopt;
      const size_t a = r.desde, b = entera ? r.hasta : std::min(r.hasta, a + sitio - 4);
      const int sn = r.sn;
      if (b == r.hasta) repetir_.pop_front();
      else r.desde = b;
      reenvios_++;
      return escribir(sn, p, a, b, !entera, ahora);
    }
    if (cola_.empty() || sitio < 3) return std::nullopt;
    sdu &s = cola_.front();
    const size_t n = std::min(s.datos.size() - s.van, sitio - 2);
    pdu p;
    p.datos.assign(s.datos.begin() + long(s.van), s.datos.begin() + long(s.van + n));
    p.empieza = s.van == 0;
    s.van += n;
    p.acaba = s.van == s.datos.size();
    p.etiqueta = s.etiqueta;
    if (p.acaba) cola_.pop_front();
    const int sn = vt_++;
    const pdu &q = tx_.emplace(sn, std::move(p)).first->second;
    return escribir(sn, q, 0, q.datos.size(), false, ahora);
  }

  recibido recibir(const bytes &d, long ahora) {
    recibido r;
    lector l{d};
    if (d.size() < 2) { r.mal = true; return r; }
    if (!l.bits(1)) { leer_estado(l, r, ahora); return r; }
    const bool tramo = l.bits(1), sondeo = l.bits(1);
    const unsigned fi = l.bits(2);
    bool sigue = l.bits(1);
    const int sn = desplegar(int(l.bits(10)), vr_);
    bool ultimo = true;
    size_t so = 0;
    if (tramo) { ultimo = l.bits(1); so = l.bits(15); }
    std::vector<size_t> largos;
    while (sigue) {
      sigue = l.bits(1);
      largos.push_back(l.bits(11));
      if (l.n > 8 * d.size()) { r.mal = true; return r; }
    }
    const size_t cab = (l.n + 7) / 8, n = d.size() - cab;
    size_t suma = 0;
    for (size_t x : largos) suma += x;
    if (cab >= d.size() || suma >= n) { r.mal = true; return r; }
    if (sondeo) debe_estado_ = true;
    if (sn < vr_ || sn >= vr_ + 512) { r.repetida = true; return r; }
    parte &p = rx_[sn];
    if (p.completa()) { r.repetida = true; return r; }
    alto_ = std::max(alto_, sn + 1);
    if (p.hay.size() < so + n) { p.hay.resize(so + n); p.datos.resize(so + n); }
    for (size_t i = 0; i < n; i++) { p.datos[so + i] = d[cab + i]; p.hay[so + i] = true; }
    // Dónde empieza un mensaje dentro de la PDU; el final del último cuenta como el principio de otro
    if (!(fi & 2)) p.cortes.insert(so);
    size_t q = so;
    for (size_t x : largos) p.cortes.insert(q += x);
    if (!(fi & 1)) p.cortes.insert(so + n);
    if (ultimo) p.final = true;
    for (auto i = rx_.find(vr_); i != rx_.end() && i->second.completa(); i = rx_.find(vr_)) {
      const parte &x = i->second;
      for (size_t k = 0; k < x.datos.size(); k++) {
        if (x.cortes.count(k)) cerrar(r);
        montando_.push_back(x.datos[k]);
      }
      if (x.cortes.count(x.datos.size())) cerrar(r);
      rx_.erase(i);
      vr_++;
    }
    return r;
  }

  // Llamar cada subtrama: al vencer t-PollRetransmit sin estado se repite la última PDU sin confirmar (5.2.2.3)
  void plazos(long ahora) {
    if (sondeo_ < 0 || ahora - sondeo_desde_ < SONDEO) return;
    sondeo_ = -1;
    if (tx_.empty() || !repetir_.empty() || !cola_.empty()) return;
    const auto i = std::prev(tx_.end());
    repite(i->first, i->second, 0, i->second.datos.size());
  }

 private:
  struct sdu { bytes datos; size_t van; int etiqueta; };
  struct pdu { bytes datos; bool empieza = false, acaba = false; int etiqueta = 0, veces = -1; };   // veces: RETX_COUNT
  struct tramo { int sn; size_t desde, hasta; };                    // [desde, hasta)
  struct parte {
    bytes datos;
    std::vector<bool> hay;
    std::set<size_t> cortes;
    bool final = false;                                             // ha llegado su último trozo: se sabe cuánto mide
    bool completa() const { return final && std::ranges::all_of(hay, [](bool x) { return x; }); }
  };
  struct escritor {
    bytes v;
    size_t n = 0;
    void bits(unsigned x, int ancho) {
      for (int i = ancho - 1; i >= 0; i--, n++) {
        if (n % 8 == 0) v.push_back(0);
        v.back() |= uint8_t((x >> i & 1) << (7 - n % 8));
      }
    }
  };
  struct lector {
    const bytes &v;
    size_t n = 0;
    unsigned bits(int ancho) {
      unsigned x = 0;
      for (int i = 0; i < ancho; i++, n++) x = x << 1 | (n / 8 < v.size() ? v[n / 8] >> (7 - n % 8) & 1u : 0u);
      return x;
    }
  };
  // Por dentro los números de secuencia no dan la vuelta; en el aire van módulo 1024
  static int desplegar(int sn, int cerca) {
    int d = (sn - cerca) % 1024;
    if (d < -512) d += 1024;
    if (d >= 512) d -= 1024;
    return cerca + d;
  }

  bytes escribir(int sn, const pdu &p, size_t a, size_t b, bool tramo, long ahora) {
    const bool sondeo = cola_.empty() && repetir_.empty();          // no queda nada más por mandar (5.2.2.1)
    escritor w;
    w.bits(1, 1);
    w.bits(tramo, 1);
    w.bits(sondeo, 1);
    w.bits(!(a == 0 && p.empieza), 1);
    w.bits(!(b == p.datos.size() && p.acaba), 1);
    w.bits(0, 1);
    w.bits(unsigned(sn % 1024), 10);
    if (tramo) { w.bits(b == p.datos.size(), 1); w.bits(unsigned(a), 15); }
    w.v.insert(w.v.end(), p.datos.begin() + long(a), p.datos.begin() + long(b));
    if (sondeo) { sondeo_ = vt_ - 1; sondeo_desde_ = ahora; }
    return w.v;
  }
  int intentos_;

  // contar: una vez por estado y PDU, aunque pida varios trozos (5.2.1)
  void repite(int sn, pdu &p, size_t a, size_t b, bool contar = true) {
    if (std::ranges::any_of(repetir_, [&](const tramo &t) { return t.sn == sn && t.desde <= a && t.hasta >= b; })) return;
    if (contar && ++p.veces >= intentos_) agotado_ = true;
    repetir_.push_back({sn, a, b});
  }
  void leer_estado(lector &l, recibido &r, long) {
    r.estado = true;
    if (l.bits(3)) { r.mal = true; return; }
    const int ack = desplegar(int(l.bits(10)), vt_);
    bool sigue = l.bits(1);
    std::set<int> faltan;
    while (sigue) {
      const int sn = desplegar(int(l.bits(10)), vt_);
      sigue = l.bits(1);
      const bool parte = l.bits(1);
      size_t a = 0, b = 0x7fff;
      if (parte) { a = l.bits(15); b = l.bits(15); }
      if (l.n > 8 * l.v.size()) { r.mal = true; return; }
      const bool primera = faltan.insert(sn).second;
      if (const auto i = tx_.find(sn); i != tx_.end()) {
        const size_t n = i->second.datos.size();
        if (a < n) repite(sn, i->second, a, std::min(b + 1, n), primera);
      }
    }
    if (sondeo_ >= 0 && (sondeo_ < ack || faltan.count(sondeo_))) sondeo_ = -1;
    std::set<int> tocados;
    for (auto i = tx_.begin(); i != tx_.end() && i->first < ack;) {
      if (faltan.count(i->first)) { ++i; continue; }
      tocados.insert(i->second.etiqueta);
      std::erase_if(repetir_, [&](const tramo &t) { return t.sn == i->first; });
      i = tx_.erase(i);
    }
    for (int e : tocados)
      if (std::ranges::none_of(tx_, [=](const auto &x) { return x.second.etiqueta == e; }) &&
          std::ranges::none_of(cola_, [=](const sdu &s) { return s.etiqueta == e; }))
        r.confirmados.push_back(e);
  }
  void cerrar(recibido &r) {
    if (!montando_.empty()) r.sdus.push_back(std::exchange(montando_, {}));
  }

  std::deque<sdu> cola_;
  std::map<int, pdu> tx_;                                           // enviadas y sin confirmar
  std::deque<tramo> repetir_;
  int vt_ = 0, sondeo_ = -1, reenvios_ = 0;
  long sondeo_desde_ = 0;
  bool agotado_ = false, debe_estado_ = false;
  std::map<int, parte> rx_;
  int vr_ = 0, alto_ = 0;                                           // la siguiente que se espera y la más alta vista, más uno
  bytes montando_;
};

}  // namespace nb::sim
