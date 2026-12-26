// nextGeNBIot: la capa de radio (nb/radio) con un equipo y un MAC simulados.
//   g++ -std=c++20 -O2 -mavx2 -ffp-contract=off -Wall -Wextra -Werror nb/pruebas/radio.cpp nb/radio/nb_radio.cpp
//       nb/phy/dl/nb_dl.cpp nb/phy/ul/nb_ul.cpp -Inb/radio -Inb/mac -Inb/phy/dl -Inb/phy/ul -o /tmp/radio && /tmp/radio
#include <algorithm>
#include <complex>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <numbers>
#include <string>
#include <vector>
#include "nb_radio.h"
#include "ofdm.hpp"
#include "ordenes.hpp"

#define EXIGE(x) do { if (!(x)) { std::printf("FALLA %s:%d: %s\n", __FILE__, __LINE__, #x); std::exit(1); } } while (0)

static std::uint32_t semilla = 1;
static std::uint32_t azar() { semilla = semilla * 1664525u + 1013904223u; return semilla >> 8; }

// N subportadoras al azar, de amplitudes entre 1 y el fondo de escala; una de cada cuatro, solo las 12 de NB-IoT
template <int N> static void subportadoras(std::int32_t *x, int v) {
  const std::uint32_t mascara = 0xFFFFu >> azar() % 16;
  const int ini = v % 4 ? 0 : int(azar() % (N - 12)), fin = v % 4 ? N : ini + 12;
  const auto valor = [&] { return (int(azar() & mascara) - int(mascara / 2)) & 0xFFFF; };
  for (int i = 0; i < N; i++) x[i] = i < ini || i >= fin ? 0 : std::int32_t(std::uint32_t(valor()) << 16 | std::uint32_t(valor()));
}

// Las huellas son las de idft128 e idft512 de OAI con las mismas entradas
template <int N> static std::uint64_t huella() {
  alignas(32) std::int32_t x[N], y[N];
  std::uint64_t h = 0xCBF29CE484222325;
  semilla = N;
  for (int v = 0; v < 10000; v++) {
    subportadoras<N>(x, v);
    nb::radio::transformada::idft<N>(x, y, 0);
    for (const auto s : y) h = (h ^ std::uint32_t(s)) * 0x100000001B3;
  }
  return h;
}

// Frente a la definición, en coma flotante: la suma de X[k] e^(j2πkn/N), entre 8√2 con 128 puntos y entre 16√2 con 512
template <int N> static double error_maximo() {
  std::int32_t x[N], y[N];
  double peor = 0;
  for (int v = 0; v < 5; v++) {
    for (auto &s : x) s = std::int32_t((azar() % 1024 << 16 | azar() % 1024) - (512 << 16 | 512));
    nb::radio::transformada::idft<N>(x, y, 0);
    for (int n = 0; n < N; n++) {
      std::complex<double> s = 0;
      for (int k = 0; k < N; k++) s += std::polar(1.0, 2 * std::numbers::pi * (k * n % N) / N) * std::complex<double>(std::int16_t(x[k]), x[k] >> 16);
      s /= (N == 128 ? 8 : 16) * std::numbers::sqrt2;
      peor = std::max({peor, std::abs(s.real() - std::int16_t(y[n])), std::abs(s.imag() - (y[n] >> 16))});
    }
  }
  return peor;
}

static void modulador() {
  EXIGE(huella<128>() == 0x41097BC81CD4D11B && huella<512>() == 0xEE2B20D416E97989);
  EXIGE(error_maximo<128>() < 12 && error_maximo<512>() < 12);   // redondea siempre hacia abajo, en cada paso

  // Cada símbolo en su sitio, con su prefijo y su escala, que es «short << bits» en I y en Q
  for (int q : {1, 4})
    for (int bits = 0; bits < 8; bits++) {
      const int puntos = 128 * q;
      const nb::radio::Ofdm o{puntos, 10 * q, 9 * q};
      EXIGE(o.subtrama() == 1920 * q);
      static std::int32_t rejilla[14 * 512], iq[7680 + 1], s[512];
      for (auto &x : rejilla) x = std::int32_t(azar() & 0x07FF07FF);
      iq[o.subtrama()] = -7;
      o.modular(rejilla, iq, bits);
      const std::int32_t *p = iq;
      for (int l = 0; l < 14; l++) {
        if (q == 4) nb::radio::transformada::idft<512>(rejilla + l * puntos, s, 0);
        else nb::radio::transformada::idft<128>(rejilla + l * puntos, s, 0);
        const int cp = l == 0 || l == 7 ? 10 * q : 9 * q;
        for (int i = -cp; i < puntos; i++) {
          const std::uint32_t x = std::uint32_t(s[(i + puntos) % puntos]);
          EXIGE(std::uint32_t(*p++) == ((x >> 16 << bits) << 16 | (x << bits & 0xFFFF)));
        }
      }
      EXIGE(p == iq + o.subtrama() && *p == -7);
    }
}

static void dci() {
  using namespace nb::radio;
  // TS 36.213, tabla 16.6-1
  const int tabla[][5] = {{1, 1, 0, 0, 0}, {2, 1, 2, 0, 0}, {4, 1, 2, 4, 0}, {8, 1, 2, 4, 8}, {16, 2, 4, 8, 16}, {2048, 256, 512, 1024, 2048}};
  for (auto &f : tabla)
    for (int k = 0; k < 4; k++) EXIGE(repeticiones_dci(k, f[0]) == f[k + 1]);
  // Cada campo en su sitio (TS 36.212 6.4.3.1 y 6.4.3.2): se rellena entero uno cada vez
  auto bits = [](std::array<std::uint8_t, 3> x) { return (x[0] << 16 | x[1] << 8 | x[2]) >> 1; };
  nb_mac_dci_t d{};
  auto campo = [&](std::uint8_t &c, int v, bool n1, int espera) {
    c = std::uint8_t(v);
    EXIGE(bits(n1 ? dci_n1(d) : dci_n0(d)) == (n1 ? 1 << 22 : 0) + espera);
    c = 0;
  };
  campo(d.tono, 63, false, 63 << 16); campo(d.recurso, 7, false, 7 << 13); campo(d.retardo, 3, false, 3 << 11);
  campo(d.mcs, 15, false, 15 << 7); campo(d.rep, 7, false, 7 << 3); campo(d.ndi, 1, false, 1 << 2); campo(d.dci_rep, 3, false, 3);
  EXIGE(bits(dci_n0(d, 1)) == 1 << 6);
  campo(d.retardo, 15, true, 15 << 18); campo(d.recurso, 7, true, 7 << 15); campo(d.mcs, 15, true, 15 << 11);
  campo(d.rep, 15, true, 15 << 7); campo(d.ndi, 1, true, 1 << 6); campo(d.ack, 15, true, 15 << 2); campo(d.dci_rep, 3, true, 3);
  auto n2 = [&](std::uint8_t &c, int v, int espera) {                // la de los avisos (TS 36.212 6.4.3.3)
    c = std::uint8_t(v);
    const auto x = dci_n2(d);
    EXIGE((x[0] << 8 | x[1]) >> 1 == (1 << 14) + espera);
    c = 0;
  };
  n2(d.recurso, 7, 7 << 11); n2(d.mcs, 15, 15 << 7); n2(d.rep, 15, 15 << 3); n2(d.dci_rep, 7, 7);
}

// ---- El bucle
static std::vector<std::uint32_t> turnos;
static std::string registro;
static nb_mac_orden_t orden;
static const nb_mac_orden_t *turno(std::uint32_t t, const nb_radio_recibido_t *r) {
  EXIGE(!r->n_preambulos && !r->bloque && !r->hay_ack && r->trama_preambulo == -1);   // sin señal, nada
  turnos.push_back(t);
  return &orden;
}
static void anotar(int, const char *l) { registro += l; registro += '\n'; }

struct Equipo {
  std::int64_t marca = 1000;
  int lecturas = 0, salto_en = -1, salto = 0, corta_lectura = -1, corta_escritura = -1, salir_en = -1;
  volatile int salir = 0;
  std::vector<std::int64_t> emitidas;
  std::vector<std::vector<std::int32_t>> iq;
};
static int leer(void *q, std::int64_t *marca, std::int32_t *iq, int n) {
  auto &e = *static_cast<Equipo *>(q);
  if (e.lecturas == e.salto_en) e.marca += e.salto;
  std::memset(iq, 0, std::size_t(n) * 4);
  *marca = e.marca;
  e.marca += n;
  if (e.lecturas == e.salir_en) e.salir = 1;
  return e.lecturas++ == e.corta_lectura ? n - 1 : n;
}
static int emitir(void *q, std::int64_t marca, std::int32_t *iq, int n) {
  auto &e = *static_cast<Equipo *>(q);
  const bool corta = int(e.emitidas.size()) == e.corta_escritura;
  e.emitidas.push_back(marca);
  e.iq.emplace_back(iq, iq + n);
  return corta ? 0 : n;
}

static void bucle(int n_rb, int adelanto) {
  const int n = n_rb == 25 ? 7680 : 1920, V = 1024 * 10240;
  nb_radio_config_t c{};
  c.n_rb = n_rb; c.pci = 1; c.modo = 3; c.rel13_5 = 1; c.tx_escala = 2; c.adelanto = adelanto; c.nuevo = 1; c.hsfn_inicial = 7;
  const nb_radio_entorno_t e{turno, anotar};
  const auto correr = [&](Equipo &q) {
    turnos.clear();
    registro.clear();
    EXIGE(nb_radio_configurar(&c, &e) == 0);
    nb_radio_acceso(320, 8, 0, 12, 4, 10);
    const nb_radio_equipo_t r{&q, leer, emitir, 13, 0};
    return nb_radio_correr(&r, &q.salir);
  };
  // Normal: un turno por subtrama y lo emitido, a su distancia; se para donde se le pide
  Equipo a;
  a.salir_en = 40;
  EXIGE(correr(a) == nullptr && turnos.size() == 40 && a.emitidas.size() == 40);
  for (int i = 0; i < 40; i++) {
    EXIGE(turnos[std::size_t(i)] == 7u * 10240 + unsigned(i));
    EXIGE(a.emitidas[std::size_t(i)] == 1000 + std::int64_t(i + adelanto) * n - 13);
  }
  // Lo emitido en i es la subtrama i + adelanto: la NPSS sale en la 5, y se repite igual a las diez
  const int primera = 5 - adelanto;
  EXIGE(a.iq[std::size_t(primera + 10)] == a.iq[std::size_t(primera + 20)]);
  EXIGE(a.iq[std::size_t(primera + 10)] != a.iq[std::size_t(primera + 11)]);
  if (adelanto == 3) for (auto x : a.iq[0]) EXIGE(x == 0x00010001);   // la 3 no se llega a armar: casi silencio
  // Un hueco de la radio: se sigue desde la marca nueva, sin perder la cuenta
  Equipo b;
  b.salir_en = 20; b.salto_en = 10; b.salto = 12345;
  EXIGE(correr(b) == nullptr && turnos.size() == 20 && turnos.back() == 7u * 10240 + 19);
  EXIGE(b.emitidas[10] - b.emitidas[9] == n + 12345 && b.emitidas[11] - b.emitidas[10] == n);
  EXIGE(registro.find("timing drift of 12345 samples") != std::string::npos);
  // Fallos del equipo
  Equipo f;
  f.corta_lectura = 5;
  const char *m = correr(f);
  EXIGE(m && !std::strcmp(m, "problem receiving samples") && f.emitidas.size() == 5);
  Equipo g;
  g.corta_escritura = 3;
  m = correr(g);
  EXIGE(m && !std::strcmp(m, "problem transmitting samples") && g.emitidas.size() == 4);
  // La vuelta de las 1024 hipertramas
  c.hsfn_inicial = 1023;
  Equipo h;
  h.salir_en = 10250;
  EXIGE(correr(h) == nullptr && turnos[10239] == unsigned(V - 1) && turnos[10240] == 0);
}

// Lo que se le pide al receptor heredado, y a quién se hace caso
static std::vector<int> pedido;
static int subtramas_heredado, dice, sigue;
static nb_radio_recibido_t visto;
static std::uint32_t orden_en;
static const nb_mac_orden_t *turno_subida(std::uint32_t t, const nb_radio_recibido_t *r) {
  static const nb_mac_orden_t nada{};
  if (r->hay_ack || r->bloque || r->medido) visto = *r;
  return t % 10240 == orden_en ? &orden : &nada;
}
static void heredado(int ul_receptor_nuevo, bool ack) {
  static const nb_radio_heredado_t h{
      [](int f, int m3, int mcs, int ru, int rep, int tono, int rv, int rnti, int n) { pedido = {f, m3, mcs, ru, rep, tono, rv, rnti, n}; sigue = 1; },
      [](const std::int16_t *, int, int) { subtramas_heredado++; },
      [](int, std::uint8_t *b, int n) { std::memset(b, 0x5A, std::size_t(n)); return subtramas_heredado == 3 ? (sigue = 0, dice) : 0; },
      [] { return sigue; }};
  nb_radio_config_t c{};
  c.n_rb = 25; c.pci = 1; c.modo = 3; c.adelanto = 4; c.nuevo = ul_receptor_nuevo; c.heredado = &h;
  const nb_radio_entorno_t e{turno_subida, anotar};
  for (int respuesta : {1, 2}) {
    if (!ack && respuesta == 2) break;
    EXIGE(nb_radio_configurar(&c, &e) == 0);
    nb_radio_acceso(320, 8, 0, 12, 4, 10);
    orden = {};
    orden.n_subidas = 1;
    orden.subida[0].ack = ack;
    orden.subida[0].rnti = 0x101;
    orden.subida[0].bytes = ack ? 0 : 20;
    orden.subida[0].dci = {0, 1, 5, 2, 1, 7, 1, 3};   // retardo, recurso, mcs, rep, ndi, ack, dci_rep, tono
    orden_en = 30;
    pedido.clear();
    visto = {};
    subtramas_heredado = 0;
    dice = respuesta;
    Equipo q;
    q.salir_en = 45;
    const nb_radio_equipo_t r{&q, leer, emitir, 0, 0};
    EXIGE(nb_radio_correr(&r, &q.salir) == nullptr);
    // En un ACK, el MCS y el recurso de la DCI son de la bajada: no se le pasan
    EXIGE(pedido == (ack ? std::vector<int>{2, 0, 0, 0, 0, 7, 0, 0x101, 16} : std::vector<int>{1, 0, 5, 1, 2, 3, 0, 0x101, 20}));
    EXIGE(subtramas_heredado == 3);                   // y deja de escuchar cuando él termina
    if (ack) EXIGE(visto.hay_ack && visto.ack == (respuesta == 1) && visto.rnti_ack == 0x101 && !visto.bloque);
    else EXIGE(!visto.hay_ack && visto.bloque && visto.bytes == 20 && visto.rnti_bloque == 0x101 && visto.bloque[19] == 0x5A);
  }
  orden = {};
}

// Qué envío de cada bloque es: a cada módem se le lleva su cuenta, aunque entre dos envíos se oiga a otros (O48)
static std::vector<nb_mac_subida_t> concedidas;
static const nb_mac_orden_t *una_cada_15(std::uint32_t t, const nb_radio_recibido_t *) {
  static nb_mac_orden_t o;
  o = {};
  const std::size_t i = t % 10240 / 15;
  if (t % 15 == 0 && i < concedidas.size()) o.n_subidas = 1, o.subida[0] = concedidas[i];
  return &o;
}
static void envios() {
  const auto datos = [](int rnti, int ndi, int bytes = 20) {
    nb_mac_subida_t s{};
    s.rnti = std::uint16_t(rnti); s.bytes = std::uint16_t(bytes); s.dci.mcs = 5; s.dci.ndi = std::uint8_t(ndi); s.dci.tono = 11;
    return s;
  };
  auto ack = datos(0x103, 1);
  ack.ack = 1;
  concedidas = {datos(0x101, 1), datos(0x102, 0), ack, datos(0x101, 1), datos(0x102, 0), datos(0x101, 1),
                datos(0x101, 0), datos(0x102, 0, 25), datos(0x101, 0, 11), datos(0x102, 0, 25), datos(0x101, 1), datos(0x101, 1)};
  const int toca[] = {1, 1, 1, 2, 2, 3, 1, 1, 1, 2, 1, 2};   // la de 11 bytes es un Msg3: ese RNTI empieza de nuevo
  nb_radio_config_t c{};
  c.n_rb = 25; c.pci = 1; c.modo = 3; c.adelanto = 4; c.nuevo = 1; c.ul_en_nprach = 1;
  const nb_radio_entorno_t e{una_cada_15, anotar};
  EXIGE(nb_radio_configurar(&c, &e) == 0);
  nb_radio_acceso(320, 300, 0, 12, 4, 10);
  registro.clear();
  Equipo q;
  q.salir_en = 15 * int(std::size(toca)) + 15;
  const nb_radio_equipo_t r{&q, leer, emitir, 0, 0};
  EXIGE(nb_radio_correr(&r, &q.salir) == nullptr);
  std::size_t p = 0;
  for (const int n : toca) {
    p = registro.find("envio ", p + 1);
    EXIGE(p != std::string::npos && std::atoi(&registro[p + 6]) == n);
  }
}

static void rechazos() {
  const nb_radio_entorno_t e{turno, anotar};
  nb_radio_config_t bien{};
  bien.n_rb = 25; bien.modo = 3; bien.adelanto = 4; bien.nuevo = 1;
  EXIGE(nb_radio_configurar(&bien, &e) == 0);
  static const nb_radio_heredado_t vacio{};
  auto mal = [&](auto cambia) { auto c = bien; cambia(c); EXIGE(nb_radio_configurar(&c, &e) == -1); };
  mal([](auto &c) { c.n_rb = 50; });
  mal([](auto &c) { c.adelanto = 2; });
  mal([](auto &c) { c.adelanto = 5; });
  mal([](auto &c) { c.nuevo = 0; });
  mal([](auto &c) { c.pci = 504; });
  mal([](auto &c) { c.n_rb = 6; c.heredado = &vacio; });
}

int main() {
  modulador();
  dci();
  rechazos();
  for (int n_rb : {25, 6})
    for (int adelanto : {4, 3}) bucle(n_rb, adelanto);
  for (int nuevo : {0, 1})
    for (bool ack : {true, false}) heredado(nuevo, ack);
  envios();
  std::puts("radio PASS");
}
