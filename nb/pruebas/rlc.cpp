// nextGeNBIot: prueba del RLC (nb/rlc) solo. El otro extremo es el del módem simulado, escrito aparte desde la norma
// (nb/sim/ue_rlc.hpp), o el mismo RLC; en medio se pierden bloques, y todo tiene que llegar entero, en orden y una vez.
//   g++ -std=c++20 -O1 -g -fsanitize=address,undefined nb/pruebas/rlc.cpp -o rlc && ./rlc
//   g++ -std=c++20 -O2 nb/pruebas/rlc.cpp -o rlc && ./rlc velocidad      lo que cuesta un mensaje
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <deque>
#include <memory>
#include <random>
#include <string_view>
#include <vector>
#include "../rlc/rlc.hpp"
#include "../sim/ue_rlc.hpp"

using nb::rlc::Ajustes, nb::rlc::Am, nb::rlc::Bytes, nb::rlc::Ms;
using V = std::vector<std::uint8_t>;

#define EXIGE(x, ...) do { if (!(x)) { std::printf("FALLA %s:%d: %s ", __FILE__, __LINE__, #x); \
  std::printf(" " __VA_ARGS__); std::puts(""); std::exit(1); } } while (0)

static std::unique_ptr<Am> nuevo(Ajustes a = {}) { return std::make_unique<Am>(a); }
static V saca(Am &r, int sitio, Ms t = 0) {
  V p(std::size_t(sitio), 0xEE);
  const int n = r.saca(p, t);
  EXIGE(n >= 0 && n <= sitio, "%d de %d", n, sitio);
  p.resize(std::size_t(n));
  return p;
}
static std::vector<V> da(Am &r, const V &p) {
  std::vector<V> v;
  const char *mal = r.llega(p, [&](Bytes b) { v.emplace_back(b.begin(), b.end()); });
  EXIGE(!mal, "%s", mal);
  return v;
}
static V serie(int n, int desde = 0) {
  V v(static_cast<std::size_t>(n));
  for (int i = 0; i < n; i++) v[std::size_t(i)] = std::uint8_t(desde + i);
  return v;
}
static V hex(std::string_view s) {
  V v;
  for (std::size_t i = 0; i + 1 < s.size(); i += s[i + 2 < s.size() ? i + 2 : i] == ' ' ? 3 : 2)
    v.push_back(std::uint8_t(std::strtol(std::string(s.substr(i, 2)).c_str(), nullptr, 16)));
  return v;
}

// Byte a byte, hechas a mano con TS 36.322 6.2.1
static void a_mano() {
  {  // Un mensaje en dos PDU, y el estado que las confirma
    auto r = nuevo();
    EXIGE(r->enviar(serie(6)) && r->datos());
    EXIGE(saca(*r, 6) == hex("88 00 00 01 02 03"));                  // D, FI = 01: empieza aquí y sigue
    EXIGE(saca(*r, 6) == hex("B0 01 04 05"));                        // la última pide estado: FI = 10
    EXIGE(!r->datos() && saca(*r, 50).empty());
    EXIGE(da(*r, hex("00 08")).empty());                             // ACK_SN 2
    r->plazos(10000);
    EXIGE(!r->datos());
  }
  {  // Tres mensajes en una: dos longitudes de 11 bits y sus E
    auto r = nuevo();
    r->enviar(serie(2)), r->enviar(serie(3, 0x10)), r->enviar(serie(1, 0x20));
    EXIGE(saca(*r, 40) == hex("A4 00 80 20 03 00 01 10 11 12 20"));
    EXIGE(da(*r, hex("00 06 00 00")) .empty() && r->datos());         // ACK_SN 1, NACK_SN 0
    EXIGE(saca(*r, 40) == hex("A4 00 80 20 03 00 01 10 11 12 20"));   // el reenvío, igual
    EXIGE(da(*r, hex("00 06 00 00")).empty());
    // En nueve bytes no cabe: dos trozos, cada uno con su LSF y su SO, y las longitudes de los mensajes que acaban dentro
    EXIGE(saca(*r, 9) == hex("CC 00 00 00 00 20 00 01 10"));
    EXIGE(saca(*r, 9) == hex("F4 00 80 03 00 20 11 12 20"));
  }
  {  // Reenvío de un trozo: NACK con SOstart 2 y SOend 4
    auto r = nuevo();
    r->enviar(serie(8));
    saca(*r, 40);
    // 0000 0000000001 1 | 0000000000 0 1 | 000000000000010 | 000000000000100
    EXIGE(da(*r, hex("00 06 00 20 00 80 02 00")).empty());
    EXIGE(saca(*r, 40) == hex("F8 00 00 02 02 03 04"));               // RF, P, FI = 11, LSF = 0, SO = 2
  }
  {  // Al recibir: un hueco se pide sin esperar a que pregunten, y al llenarlo salen los dos en orden
    auto r = nuevo();
    EXIGE(da(*r, hex("80 01 AA")).empty() && r->debe_estado() && r->falta_algo());
    EXIGE(saca(*r, 10) == hex("00 0A 00 00"));                        // ACK_SN 2, NACK_SN 0
    EXIGE(!r->debe_estado());
    EXIGE((da(*r, hex("A0 00 BB")) == std::vector<V>{{0xBB}, {0xAA}}));
    EXIGE(!r->falta_algo() && saca(*r, 10) == hex("00 08"));
    EXIGE(da(*r, hex("A0 00 BB")).empty() && r->debe_estado());       // repetida: no sale otra vez, pero se confirma
  }
  {  // Una PDU que sigue a un mensaje del que no se vio el principio: no se entrega un trozo como si fuera entero
    auto r = nuevo();
    EXIGE(da(*r, hex("90 00 AA BB")).empty());
    EXIGE((da(*r, hex("80 01 CC")) == std::vector<V>{{0xCC}}));
  }
}

static void malas() {
  for (const char *s : {"", "80", "00", "80 00", "84 00 00", "84 00 00 00 11", "84 00 00 90 11", "84 00 80 10 01 11", "10 00", "00 08", "00 06 00", "00 06 00 40",
                        "C0 00 81 40 11", "C0 00 7F FF 11"}) {
    auto r = nuevo();
    r->enviar(serie(8));
    saca(*r, 40);
    const V p = hex(s);
    int salen = 0;
    EXIGE(r->llega(p, [&](Bytes) { salen++; }) && !salen, "se da por buena %s", s);
    EXIGE(!r->datos() && !r->debe_estado());
    EXIGE((da(*r, hex("80 00 AA")) == std::vector<V>{{0xAA}}), "y despues de %s no sigue", s);
  }
  {  // Trozos que se contradicen: el segundo se tira
    auto r = nuevo();
    da(*r, hex("C8 00 80 02 11 22"));                                 // el último, y acaba en el 4
    EXIGE(r->llega(hex("C8 00 00 04 11"), [](Bytes) {}));
    EXIGE(r->llega(hex("C8 00 80 00 11"), [](Bytes) {}));
  }
  for (const int largo : {nb::rlc::SUBIDA_MAX, nb::rlc::SUBIDA_MAX + 1}) {   // el más largo que cabe y uno más, y detrás otro corto
    auto r = nuevo();
    std::vector<V> salen;
    int quejas = 0;
    for (int a = 0, sn = 0; a < largo + 1; a += 100, sn++) {
      const int b = std::min(a + 100, largo + 1), li = largo > a && largo < b ? largo - a : 0;
      V p = {std::uint8_t(0x80 | (a && a != largo) << 4 | (b < largo) << 3 | (li > 0) << 2), std::uint8_t(sn)};
      if (li) p.push_back(std::uint8_t(li >> 4)), p.push_back(std::uint8_t(li << 4));
      p.resize(p.size() + std::size_t(b - a), 0xCC);
      quejas += r->llega(p, [&](Bytes m) { salen.emplace_back(m.begin(), m.end()); }) != nullptr;
    }
    const bool cabe = largo == nb::rlc::SUBIDA_MAX;
    EXIGE(quejas == !cabe && salen.size() == 1u + cabe && salen.back() == V{0xCC}, "%d %zu", quejas, salen.size());
    EXIGE(!cabe || salen[0] == V(std::size_t(largo), 0xCC));
  }
}

// Plazos, sondeos y límites
static void plazos() {
  {  // Nadie contesta: se repite la última, cinco veces en total antes de darse por vencido
    auto r = nuevo();
    r->enviar(serie(10));
    saca(*r, 40, 0);
    r->bloque(true, 100);
    int envios = 1;
    for (Ms t = 0; t < 10000 && !r->agotado(); t++) {
      r->plazos(t);
      if (!r->datos() || r->agotado()) continue;
      EXIGE(t == 100 + 600 * envios - 100, "envio %d en %lld", envios, (long long)t);
      EXIGE(saca(*r, 40, t)[0] == 0xA0);
      r->bloque(true, t + 100);
      envios++;
    }
    EXIGE(r->agotado() && envios == 5, "%d", envios);
  }
  {  // El bloque no llega: se repite sin esperar
    auto r = nuevo();
    r->enviar(serie(60));
    const V a = saca(*r, 40), b = saca(*r, 40);
    r->bloque(false, 0);
    EXIGE(r->datos() && saca(*r, 40)[1] == 0 && saca(*r, 40) == b && !r->datos() && r->reenvios() == 2);
  }
  {  // El estado perdido se vuelve a mandar
    auto r = nuevo();
    da(*r, hex("A0 00 11"));
    const V e = saca(*r, 40);
    EXIGE(!r->debe_estado());
    r->bloque(false, 0);
    EXIGE(saca(*r, 40) == e);
  }
  {  // pollPDU 4: cada cuatro, y la última
    auto r = nuevo();
    r->enviar(serie(100));
    for (int i = 0; i < 10; i++) EXIGE(!!(saca(*r, 12)[0] & 0x20) == (i % 4 == 3 || i == 9), "%d", i);
  }
  {  // No caben más: ni se guarda a medias ni se pierde lo que ya había
    auto r = nuevo();
    int n = 0;
    while (r->enviar(serie(1500, n))) n++;
    EXIGE(n == 21, "%d", n);
    EXIGE(!r->enviar(V(1601)) && !r->enviar(V()));
    auto otro = nuevo();
    int salen = 0;
    for (Ms t = 0; salen < n && t < 100000; t++) {
      r->plazos(t), otro->plazos(t);
      if (const V p = saca(*r, 80, t); !p.empty())
        for (const V &x : da(*otro, p)) { EXIGE(x == serie(1500, salen), "%d", salen); salen++; }
      if (otro->debe_estado()) da(*r, saca(*otro, 20, t));
    }
    EXIGE(salen == n && r->enviar(serie(1500)), "%d", salen);
  }
  {  // Doscientos cincuenta y seis mensajes de un byte: el tope de los que se apuntan
    auto r = nuevo();
    int n = 0;
    while (r->enviar(serie(1))) n++;
    EXIGE(n == 255, "%d", n);
    EXIGE(saca(*r, 85)[0] == 0x84);
  }
}

// Los dos sentidos a la vez, con bloques de cualquier tamaño y pérdidas en los dos. MAL: además llega basura
struct Medida { long bloques = 0, reenvios = 0, mensajes = 0; };
static Medida contra_el_modem(unsigned semilla, int pierde, bool avisa) {
  std::mt19937 g(semilla);
  const auto uno_de = [&](int k) { return k && int(g() % unsigned(k)) == 0; };
  auto r = nuevo({.sondeo = 500, .cada_pdus = semilla % 3 ? 4 : 0, .cada_bytes = semilla % 5 ? 0 : 100, .reenvios = 200});
  nb::sim::rlc_am ue(1000000);
  std::deque<V> baja, sube;
  Medida m;
  int vivos = 0;
  Ms t = 0;
  for (; t < 400000; t += 10) {
    const bool fin = t > 300000;
    if (!fin && uno_de(25) && r->enviar(baja.emplace_back(serie(1 + int(uno_de(6) ? g() % 1600 : g() % 90), int(g()))))) vivos++;
    else if (!fin && !baja.empty() && int(baja.size()) > vivos) baja.pop_back();
    if (!fin && uno_de(30)) ue.enviar(sube.emplace_back(serie(1 + int(uno_de(6) ? g() % 1600 : g() % 90), int(g()))), 0);
    r->plazos(t), ue.plazos(t);
    const bool turno = uno_de(3);                                     // uno por vez, como en NB-IoT
    if (turno) {
      const int sitio = 5 + int(g() % 120);
      const V a = saca(*r, sitio, t), b = a.empty() || sitio - int(a.size()) < 5 ? V() : saca(*r, sitio - int(a.size()), t);
      const bool llega = !uno_de(pierde);
      if (!a.empty()) m.bloques++;
      if (llega) for (const V &p : {a, b}) if (!p.empty()) {
        const auto x = ue.recibir(p, t);
        EXIGE(!x.mal, "el modem no la entiende");
        for (const auto &s : x.sdus) { EXIGE(!baja.empty() && s == baja.front(), "bajada: otro mensaje"); baja.pop_front(); vivos--; m.mensajes++; }
      }
      if (!a.empty() && (llega || avisa)) r->bloque(llega, t);
    } else {
      const std::size_t sitio = 5 + g() % 300;
      std::vector<V> ps;
      std::size_t van = 0;
      if (auto e = ue.estado(sitio)) van = e->size(), ps.push_back(*e);
      if (sitio - van > 6) if (auto d = ue.datos(sitio - van, t)) ps.push_back(*d);
      if (uno_de(pierde)) continue;
      for (const V &p : ps)
        for (const V &s : da(*r, p)) { EXIGE(!sube.empty() && s == sube.front(), "subida: otro mensaje"); sube.pop_front(); m.mensajes++; }
    }
  }
  EXIGE(baja.empty() && sube.empty() && !r->datos(), "semilla %u, una de %d: quedan %zu y %zu", semilla, pierde, baja.size(), sube.size());
  m.reenvios = r->reenvios();
  return m;
}

// Basura y PDU buenas con algún bit cambiado, en cualquier orden: ni se sale de sus tablas ni entrega nada imposible
static long basura(unsigned semilla, long n) {
  std::mt19937 g(semilla);
  auto r = nuevo(), otro = nuevo();
  long suma = 0, buenas = 0;
  for (long i = 0; i < n; i++) {
    if (g() % 4 == 0) r->enviar(serie(1 + int(g() % 1600)));
    if (g() % 4 == 0) otro->enviar(serie(1 + int(g() % 1600)));
    V p;
    switch (g() % 4) {
      case 0: p.resize(g() % 330); for (auto &x : p) x = std::uint8_t(g()); break;
      case 1: p.resize(g() % 40); for (auto &x : p) x = std::uint8_t(g()); if (!p.empty()) p[0] &= 0x0F; break;   // estados
      default: p = saca(*otro, 2 + int(g() % 300), i); if (g() % 2 && !p.empty()) p[g() % p.size()] ^= std::uint8_t(1 << g() % 8);
    }
    const char *mal = r->llega(p, [&](Bytes b) { EXIGE(!b.empty() && b.size() <= nb::rlc::SUBIDA_MAX); for (const auto x : b) suma += x; });
    buenas += !mal;
    r->plazos(i);
    const V q = saca(*r, int(g() % 300), i);
    if (g() % 3) otro->llega(q, [&](Bytes b) { for (const auto x : b) suma += x; });
    if (g() % 8 == 0) r->bloque(g() % 2, i);
    otro->plazos(i);
    if (g() % 3000 == 0) r = nuevo();
    if (g() % 3000 == 0) otro = nuevo();
  }
  return suma ? buenas : 0;
}

static void velocidad() {
  auto a = nuevo(), b = nuevo();
  const V m = serie(100);
  std::array<std::uint8_t, 85> p;
  long n = 0;
  const auto t0 = std::chrono::steady_clock::now();
  for (Ms t = 0; t < 3000000; t++) {
    if (!a->datos()) a->enviar(m);
    if (const int k = a->saca(p, t)) b->llega(Bytes(p).first(std::size_t(k)), [&](Bytes) { n++; });
    if (b->debe_estado()) { const int k = b->saca(p, t); a->llega(Bytes(p).first(std::size_t(k)), [](Bytes) {}); }
  }
  const double ns = std::chrono::duration<double, std::nano>(std::chrono::steady_clock::now() - t0).count();
  std::printf("%ld mensajes de 100 bytes: %.0f ns cada uno, los dos extremos; %zu bytes por conexion\n", n, ns / double(n), sizeof(Am));
}

int main(int argc, char **argv) {
  if (argc > 1 && std::string_view(argv[1]) == "velocidad") return velocidad(), 0;
  const int n = argc > 1 ? std::atoi(argv[1]) : 24;
  a_mano();
  malas();
  plazos();
  for (const int pierde : {0, 20, 5, 2}) for (const bool avisa : {false, true}) {
    Medida s;
    for (int k = 0; k < n; k++) {
      const Medida m = contra_el_modem(unsigned(k), pierde, avisa);
      s.bloques += m.bloques, s.reenvios += m.reenvios, s.mensajes += m.mensajes;
    }
    std::printf("se pierde %s%d%s: %ld mensajes, %ld bloques, %ld reenvios\n", pierde ? "uno de " : "", pierde, avisa ? ", y se sabe" : "", s.mensajes, s.bloques, s.reenvios);
  }
  long buenas = 0;
  for (unsigned k = 0; k < 4; k++) buenas += basura(k, 5000L * n);
  std::printf("RLC PASS: %ld PDU al azar, %ld con sentido\n", 20000L * n, buenas);
}
