// nextGeNBIot: prueba del MAC (nb/mac) sin eNB. Recorre lo que el UE simulado no provoca y comprueba en cada subtrama, con
// un juez aparte, que lo que emite y escucha cabe en la rejilla, no se solapa y es lo que anuncia cada DCI.
//   g++ -std=c++20 -O1 -g -fsanitize=address,undefined nb/pruebas/mac.cpp -o mac && ./mac
#include <cstdlib>
#include <map>
#include <random>
#include <set>
#include <string>
#include "../mac/mac.hpp"

using namespace nb::mac;
static void contar();
#define EXIGE(x, ...) do { if (!(x)) { std::printf("FALLA %s:%d (subtrama %lld): %s ", __FILE__, __LINE__, (long long)t, #x); \
  std::printf(" " __VA_ARGS__); std::puts(""); contar(); std::exit(1); } } while (0)

static std::vector<std::string> registro;
static void contar() { for (std::size_t i = registro.size() > 12 ? registro.size() - 12 : 0; i < registro.size(); i++) std::printf("  | %s\n", registro[i].c_str()); }
static int en_rlc;                                        // bytes pendientes en el RLC de mentira
static long entregados;
static const std::uint8_t MSG4[10] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10}, SI[85] = {0xAB};

static nb_mac_config_t config(bool mejoras) {
  return {.sib1_periodo = 16, .sib1_inicio = 0, .si_ventana = 160, .si_cada = 4, .si_desfase = 10, .si_repeticion = 40,
          .si_bits = 680, .si = SI, .css_rmax = {8, 8, 8}, .css_g = mejoras ? 4 : 32, .rar_ventana = 512, .contencion = 1024,
          .uss_rmax = 4, .uss_g = 8, .ack_rep = 1,
          .nprach_periodo = 320, .nprach_ocupa = 20, .msg3_mcs = 2, .un_receptor = mejoras, .tono_apartado = mejoras ? 11 : -1,
          .ul_adaptativa = mejoras};
}
static const nb_mac_entorno_t ENTORNO{
    [](std::uint16_t, int) { return en_rlc; },
    [](std::uint16_t, int cabe, std::uint8_t *p) { const int n = std::min(en_rlc, cabe - 5 > 0 ? cabe - 5 : 0); std::fill_n(p, n, 0x5A); en_rlc -= n; return n; },
    [](std::uint16_t, int, const std::uint8_t *p, int n) { for (int i = 0; i < n; i++) entregados += p[i] | 1; },
    [](std::uint16_t, const std::uint8_t *, int n) { return n == 9 ? MSG4 : nullptr; },
    [](const char *s) { registro.emplace_back(s); }};
static int veces(const char *s) { return int(std::ranges::count_if(registro, [=](const auto &l) { return l.find(s) != l.npos; })); }

struct Banco {
  explicit Banco(bool mejoras, Sf inicio = 4) : c(config(mejoras)), mac(c, ENTORNO), t(inicio) { registro.clear(); en_rlc = 0; mac.abrir(t); }

  nb_mac_config_t c;
  Mac mac;
  Sf t;
  Sf bajada_hasta = -1;                                   // fin de lo último emitido
  std::map<Sf, std::pair<std::uint16_t, int>> esperado;   // NPDSCH anunciados: cuándo, para quién y cuántos bits
  std::map<int, Sf> tono_hasta;
  Sf radio_hasta = -1;
  std::multimap<Sf, nb_mac_subida_t> subidas;             // por cuándo acaban
  nb_mac_orden_t o{};
  long dci = 0;

  bool util(Sf x) const {                                 // con otra fórmula que recursos.hpp
    static const std::set<int> FIJAS{0, 5, 9, 10, 14 - 10};
    const int s = int(x % 20);
    (void)FIJAS;
    return s != 0 && s != 4 && s != 5 && s != 9 && s != 10 && s != 15;   // SIB1 en todas las tramas pares con este periodo
  }
  Sf avanza(Sf x, int n) const { for (;; x++) if (util(x) && --n == 0) return x; }

  void paso(bool datos = false, bool libera = false) {
    o = mac.cerrar(datos, libera);
    const auto &b = o.bajada;
    if (t % 10 == 0) EXIGE(b.que == NB_MAC_MIB);
    else if (t % 20 == 4) EXIGE(b.que == NB_MAC_SIB1);
    else if (b.que != NB_MAC_NADA) {
      EXIGE(util(t));
      if (b.rnti != 0xFFFF) EXIGE(t > bajada_hasta, "se pisa con lo anterior, que acaba en %lld", (long long)bajada_hasta);
      const bool uss = b.rnti == 0x101 && b.dci.dci_rep;
      const int rmax = uss ? 4 : 8, r = uss ? 1 << b.dci.dci_rep : 1;
      if (b.que == NB_MAC_DCI_N1 || b.que == NB_MAC_DCI_N0) {
        dci++;
        const Sf k0 = t - b.desde_k0;
        EXIGE(k0 % (uss ? 32 : 8 * c.css_g) == (uss ? 8 : 0), "k0 %lld", (long long)k0);
        bajada_hasta = avanza(t, r);
        (void)rmax;
        if (b.que == NB_MAC_DCI_N1) {
          const Sf x = avanza(bajada_hasta + 5 + (b.dci.retardo <= 4 ? 4 * b.dci.retardo : 1 << b.dci.retardo), 1);
          EXIGE(esperado.emplace(x, std::pair{b.rnti, TBS_DL[b.dci.mcs][b.dci.recurso]}).second);
        }
      } else {
        EXIGE(b.pdu != nullptr);
        if (b.rnti != 0xFFFF) {
          const auto e = esperado.find(t);
          EXIGE(e != esperado.end() && e->second == std::pair(b.rnti, b.bits), "NPDSCH sin su DCI");
          esperado.erase(e);
          bajada_hasta = avanza(t, N_SF[b.dci.recurso] << b.dci.rep);
          for (int i = 0; i < b.bits / 8; i++) entregados += b.pdu[i];
        }
      }
    }
    EXIGE(esperado.empty() || esperado.begin()->first > t || (o.bajada.que == NB_MAC_DCI_N1), "falta un NPDSCH");
    for (int i = 0; i < o.n_subidas; i++) {
      const auto &s = o.subida[i];
      const Sf ini = t - 3;                               // en el aire
      const int tono = s.ack ? s.dci.ack % 4 : s.dci.tono;
      const int n = s.ack ? 2 : s.bytes == 11 && !s.dci.recurso ? 8 : 8 * N_RU[s.dci.recurso];
      if (tono < 3) EXIGE(ini % 320 >= 20 && ini / 320 == (ini + n - 1) / 320, "sobre el NPRACH");
      else EXIGE(tono == c.tono_apartado);
      EXIGE(!tono_hasta.count(tono) || tono_hasta[tono] < ini, "tono ocupado");
      if (c.un_receptor) EXIGE(ini > radio_hasta + 1, "el receptor esta con otra subida");
      tono_hasta[tono] = ini + n - 1;
      radio_hasta = std::max(radio_hasta, ini + n - 1);
      subidas.emplace(ini + n - 1 + 4, s);
    }
    mac.abrir(++t);
  }
  void sin_nada(int n) { while (n--) paso(); }

  void msg3(int queda = 0) {
    const std::uint8_t p[] = {0, std::uint8_t(queda), 0x22, 0x24, 0x68, 0xAC, 0xF1, 0x34, 0x40, 0, 0};
    mac.bloque(0x101, p);
  }
  // Conecta un módem; deja sin contestar lo que quede
  void conecta(int nacks = 0) {
    mac.preambulo(7, 0, 0, 0);
    const auto espera = [&](auto cond) { for (int i = 0; i < 2000; i++) { paso(); if (o.n_subidas && cond(o.subida[0])) return; } EXIGE(false, "no llega el turno"); };
    espera([](const auto &s) { return !s.ack; });
    sin_nada(9);
    msg3();
    for (int i = 0; i <= nacks; i++) {
      espera([](const auto &s) { return s.ack; });
      sin_nada(3);
      mac.ack(0x101, i == nacks);
    }
  }
};

static void dirigidas(bool mejoras) {
  {  // 200 preámbulos sin Msg3: no se quedan los recursos ni crece la lista, y uno normal sigue entrando
    Banco b(mejoras);
    for (int i = 0; i < 200; i++) { b.mac.preambulo(i % 48, i % 3, i, i); b.sin_nada(20); }
    b.sin_nada(3000);
    b.conecta();
  }
  {  // Msg4 rechazado: cinco envíos, o los que quepan mientras el módem espera (1024 ms), y se deja
    Banco b(mejoras);
    b.conecta(3);
    Banco d(mejoras);
    d.mac.preambulo(7, 0, 0, 0);
    int envios = 0;
    for (int i = 0; i < 6000; i++) {
      d.paso();
      if (d.o.n_subidas && !d.o.subida[0].ack) { d.sin_nada(9); d.msg3(); }
      else if (d.o.n_subidas) { envios++; d.sin_nada(3); d.mac.ack(0x101, false); }
    }
    const Sf t = d.t;
    EXIGE(envios == (mejoras ? 5 : 4), "%d envios del Msg4", envios);
  }
  {  // El módem desaparece: 12 repeticiones y silencio
    Banco b(mejoras);
    const Sf &t = b.t;
    b.conecta();
    b.sin_nada(30000);
    EXIGE(veces("SUBIDA perdida") == 12, "%d", veces("SUBIDA perdida"));
    const long antes = b.dci;
    b.sin_nada(30000);
    EXIGE(b.dci == antes, "%ld DCI a quien no esta", b.dci - antes);
    b.conecta();                                          // y puede volver
    // Se suelta la conexión y nadie confirma: a los 2 s se da por cerrada
    en_rlc = 40;
    b.paso(true, true);
    b.sin_nada(2100);
    EXIGE(veces("2 s sin confirmar") == 1);
  }
  {  // Liberación confirmada, y sin su estado RLC
    for (const bool llega : {true, false}) {
      Banco b(mejoras);
      const Sf &t = b.t;
      b.conecta();
      en_rlc = 40;
      b.paso(true, true);
      for (int i = 0; i < 3000; i++) {
        b.paso();
        if (!b.o.n_subidas) continue;
        if (b.o.subida[0].ack) { b.sin_nada(3); b.mac.ack(0x101, true); }
        else if (llega) { b.sin_nada(80); const std::uint8_t p[] = {3, 0, 1, 0, 0}; b.mac.bloque(0x101, p); }
      }
      EXIGE(veces(llega ? "confirmada por el modem" : "no llega su estado RLC") == 1);
    }
  }
  {  // Datos de bajada rechazados siempre: siete envíos con el mismo NDI y a otra cosa
    Banco b(mejoras);
    const Sf &t = b.t;
    b.conecta();
    en_rlc = 40;
    b.paso(true);
    std::map<int, int> ndi;
    for (int i = 0; i < 4000; i++) {
      b.paso();
      if (b.o.bajada.que == NB_MAC_DCI_N1) ndi[b.o.bajada.dci.ndi]++;
      if (b.o.n_subidas && b.o.subida[0].ack) { b.sin_nada(3); b.mac.ack(0x101, false); }
    }
    EXIGE(ndi.size() == 1 && ndi.begin()->second == 7, "%zu NDI, %d envios", ndi.size(), ndi.begin()->second);
  }
  {  // Acceso de un módem conectado (C-RNTI): concesión en el espacio común con su RNTI; si no hay sitio en 1 s, se olvida
    Banco b(mejoras);
    const Sf &t = b.t;
    b.conecta();
    b.mac.preambulo(9, 0, 0, 0);
    for (int i = 0; i < 2000 && !(b.o.n_subidas && b.o.subida[0].bytes == 11); i++) b.paso();
    b.sin_nada(9);
    const std::uint8_t p[11] = {0x3B, 0x1F, 0x01, 0x01, 0, 0};
    b.mac.bloque(0x101, p);
    bool comun = false;
    for (int i = 0; i < 300; i++) { b.paso(); comun |= b.o.bajada.que == NB_MAC_DCI_N0 && b.o.bajada.rmax == 8 && b.o.bajada.rnti == 0x101; }
    EXIGE(comun);
  }
}

// Cualquier cosa en cualquier momento
static long azar(bool mejoras, unsigned semilla, long n) {
  std::mt19937 g(semilla);
  const auto uno_de = [&](int k) { return int(g() % k) == 0; };
  Banco b(mejoras, semilla % 2 ? 4 : 10485760 - 5000);
  std::vector<std::uint8_t> p;
  for (long i = 0; i < n; i++) {
    if (uno_de(700)) b.mac.preambulo(g() % 48, uno_de(8) ? g() % 3 : 0, g() % 1024, g() % 4096);
    if (uno_de(900)) b.mac.ack(uno_de(5) ? g() : 0x101, g() % 2);
    const bool datos = uno_de(500);
    if (datos) en_rlc += g() % 300;
    for (auto x = b.subidas.begin(); x != b.subidas.end() && x->first <= b.t; x = b.subidas.erase(x)) {
      const auto &s = x->second;
      if (uno_de(6)) continue;                            // perdida
      if (s.ack) b.mac.ack(s.rnti, !uno_de(5));
      else if (s.bytes == 11 && !uno_de(4)) b.msg3(g() % 16);
      else {
        p.resize(s.bytes);
        for (auto &y : p) y = g();
        if (uno_de(2)) { p[0] = 0x3D; p[1] = 3; p[2] = g() % 64; }     // BSR y datos
        if (uno_de(5)) { p[0] = 0x3B; p[1] = 0x1F; p[2] = p[3] = 1; }  // C-RNTI
        b.mac.bloque(s.rnti, p);
      }
      if (uno_de(3)) b.mac.senal.medida(int(g() % 40) - 5, !uno_de(6));
    }
    b.paso(datos, uno_de(5000));
    if (registro.size() > 1000) registro.clear();
  }
  return b.dci;
}

static long cabeceras(long n) {
  std::mt19937 g(1);
  const Sf t = 0;
  long buenos = 0;
  for (long i = 0; i < n; i++) {
    std::vector<std::uint8_t> p(g() % 131);
    const int sesgo = g() % 3;
    for (std::size_t j = 0; j < p.size(); j++) p[j] = sesgo == 1 ? g() | 0x20 : sesgo == 2 && j > 2 ? g() & 0x1F : g();
    std::size_t suma = 0;
    const Bloque b = leer(p);
    for (const Parte &x : b) {
      suma += x.datos.size();
      EXIGE(x.datos.empty() || (x.datos.data() >= p.data() && x.datos.data() + x.datos.size() <= p.data() + p.size()));
      for (const auto y : x.datos) entregados += y;
    }
    EXIGE(suma <= p.size() && b.n <= 10);
    buenos += b.n > 0;
  }
  return buenos;
}

int main(int argc, char **argv) {
  const long n = argc > 1 ? std::atol(argv[1]) : 300000;
  for (const bool m : {false, true}) dirigidas(m);
  long dci = 0;
  for (unsigned s = 0; s < 8; s++) dci += azar(s & 2, s, n / 8);
  std::printf("MAC PASS: %ld subtramas al azar con %ld DCI, %ld cabeceras de %ld con contenido\n", n / 8 * 8, dci, cabeceras(n), n);
}
