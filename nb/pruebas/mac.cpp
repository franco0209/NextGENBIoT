// nextGeNBIot: prueba del MAC (nb/mac) sin eNB. Recorre lo que el UE simulado no provoca y comprueba en cada subtrama, con
// un juez aparte, que lo que emite y escucha cabe en la rejilla, no se solapa y es lo que anuncia cada DCI.
//   g++ -std=c++20 -O1 -g -fsanitize=address,undefined nb/pruebas/mac.cpp -o mac && ./mac
//   g++ -std=c++20 -O2 nb/pruebas/mac.cpp -o mac && ./mac molestia 200    mide lo que estorban los avisos a los conectados
//   ./mac avalancha 100                                                    un ping a la vez a muchos módems dormidos
#include <array>
#include <bit>
#include <cstdlib>
#include <map>
#include <random>
#include <set>
#include <string>
#include <thread>
#include "../mac/nb_mac.cpp"

using namespace nb::mac;
using nb::rlc::Ajustes, nb::rlc::Am;
static void contar();
#define EXIGE(x, ...) do { if (!(x)) { std::printf("FALLA %s:%d (subtrama %lld): %s ", __FILE__, __LINE__, (long long)t, #x); \
  std::printf(" " __VA_ARGS__); std::puts(""); contar(); std::exit(1); } } while (0)

static std::vector<std::string> registro;
static void contar() { for (std::size_t i = registro.size() > 12 ? registro.size() - 12 : 0; i < registro.size(); i++) std::printf("  | %s\n", registro[i].c_str()); }
static std::map<std::uint16_t, std::uint32_t> conexion;    // la que dio el MAC a cada RNTI en su último Msg3
static std::map<std::uint16_t, std::vector<int>> subidos;  // bytes de cada mensaje que le ha llegado al RRC
static std::vector<std::uint16_t> perdidos, inactivos;
static long entregados;
static const std::uint8_t MSG4[10] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10}, SI[85] = {0xAB};

static nb_mac_config_t config(bool mejoras, bool sin_ack) {
  return {.sib1_periodo = 16, .sib1_inicio = 0, .si_ventana = 160, .si_cada = 4, .si_desfase = 10, .si_repeticion = 40,
          .si_bits = 680, .si = SI, .css_rmax = {8, 8, 8}, .css_g = mejoras ? 4 : 32, .rar_ventana = 512, .contencion = 1024,
          .uss_rmax = 4, .uss_g = 8, .ack_rep = 1,
          .nprach_periodo = 320, .nprach_ocupa = 20, .msg3_mcs = 2, .tono_apartado = mejoras ? 11 : -1,
          .ul_adaptativa = mejoras, .turno_sin_ack = sin_ack, .aviso_ciclo = 256, .aviso_rmax = mejoras ? 4 : 1,
          .rlc = {.sondeo = 500, .cada_pdus = 4, .cada_bytes = 0, .reenvios = 4}};
}
// Un módem dormido: en su M-TMSI va también su índice, para que el juez sepa cuándo escucha
static nb_mac_aviso_t dormido(int cual, int indice) { return {std::uint16_t(indice), 1, std::uint32_t(cual << 10 | indice)}; }
static const nb_mac_entorno_t ENTORNO{
    [](std::uint16_t r, std::uint32_t c, const std::uint8_t *, int n) -> const std::uint8_t * { return n == 9 ? conexion[r] = c, MSG4 : nullptr; },
    [](std::uint16_t r, const std::uint8_t *p, int n) { subidos[r].push_back(n); for (int i = 0; i < n; i++) entregados += p[i] | 1; },
    [](std::uint16_t r) { perdidos.push_back(r); },
    [](std::uint16_t r) { inactivos.push_back(r); },
    [](const nb_mac_aviso_t *a, int n, std::uint8_t *p, int cabe) {   // cuántos son y sus M-TMSI, y ocupa lo que un Paging-NB
      const int bytes = (9 + 43 * n + 7) / 8;
      if (bytes > cabe) return 0;
      *p++ = std::uint8_t(n);
      for (int i = 0; i < n; i++, p += 4) std::memcpy(p, &a[i].m_tmsi, 4);
      return bytes;
    },
    [](const char *s) { registro.emplace_back(s); }};
static int veces(const char *s) { return int(std::ranges::count_if(registro, [=](const auto &l) { return l.find(s) != l.npos; })); }

// El otro lado de la conexión: el RLC del módem y los bloques que manda
struct Movil {
  Am rlc{Ajustes{.sondeo = 250, .cada_pdus = 0, .cada_bytes = 0, .reenvios = 8}};   // los del RRCConnectionSetup-NB
  std::vector<int> mensajes;                              // bytes de cada uno que le ha llegado entero
  std::vector<std::uint8_t> bloque;                       // lo último que se le ha mandado
  int alta = -1, repetidas = 0, malas = 0;                // la última PDU nueva; las que ya tenía y las que no entiende

  void oye() {
    for (const auto &[lcid, d] : leer(bloque)) {
      if (lcid != SRB1BIS) continue;
      if (d[0] & 0x80) {
        const int sn = (d[0] & 3) << 8 | d[1];
        if (sn <= alta) repetidas++;
        else alta = sn;
      }
      malas += rlc.llega(d, [&](nb::rlc::Bytes m) { mensajes.push_back(int(m.size())); }) != nullptr;
    }
    bloque.clear();
  }
  int cola() const { return cola_; }
  void dice(int n) { rlc.enviar(std::vector<std::uint8_t>(std::size_t(n), 0x55)); cola_ += n; }
  // Un bloque de subida: cuánto queda, el estado que deba y los datos que quepan
  std::vector<std::uint8_t> habla(int bytes, Sf t) {
    std::vector<std::uint8_t> p{0x20 | BSR_CORTO}, datos;
    for (int k = 0, sitio = bytes - 5; k < 2 && sitio > 6; k++) {
      std::vector<std::uint8_t> x(std::size_t(std::min(sitio, 127)));
      const int n = rlc.saca(x, t);
      if (!n) break;
      if (x[0] & 0x80) cola_ = std::max(0, cola_ - n + 2);
      p.insert(p.end(), {0x20 | SRB1BIS, std::uint8_t(n)});
      datos.insert(datos.end(), x.begin(), x.begin() + n);
      sitio -= n + 2;
    }
    p.push_back(RELLENO);
    p.push_back(std::uint8_t(std::ranges::lower_bound(BSR, cola_) - BSR));
    p.insert(p.end(), datos.begin(), datos.end());
    p.resize(std::size_t(bytes));
    return p;
  }

 private:
  int cola_ = 0;
};

struct Banco {
  explicit Banco(bool mejoras, bool sin_ack, Sf inicio = 4) : Banco(config(mejoras, sin_ack), inicio) {}
  explicit Banco(const nb_mac_config_t &q, Sf inicio = 4, const nb_mac_entorno_t &e = ENTORNO) : c(q), mac(c, e), t(inicio) {
    registro.clear(), conexion.clear(), subidos.clear();
    mac.abrir(t);
  }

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
    const int s = int(x % 20);
    return s != 0 && s != 4 && s != 5 && s != 9 && s != 10 && s != 15;   // SIB1 en todas las tramas pares con este periodo
  }
  Sf avanza(Sf x, int n) const { for (;; x++) if (util(x) && --n == 0) return x; }

  // Avisos: las subtramas de los SIB no cuentan, y el módem escucha en la 9 de su trama o en la primera que valga después
  bool con_si(Sf x) const { const int f = int(x / 10 % 64); return f < 16 && f % 4 == 1; }
  Sf avanza_sin_si(Sf x, int n) const { for (;; x++) if (util(x) && !con_si(x) && --n == 0) return x; }
  bool escucha(std::uint32_t m_tmsi, Sf x) const {
    const Sf suya = 10 * (m_tmsi & 1023) % 2560 + 9;
    return x >= suya && avanza_sin_si(x - (x - suya) % 2560, 1) == x;
  }
  Sf aviso_en = -1;                                       // la última DCI de aviso
  std::vector<std::pair<Sf, std::uint32_t>> avisados;     // y a quién

  std::map<std::uint16_t, Sf> dl_fin, ul_fin;             // semidúplex: cada módem oye o habla
  Sf si_ini = -1;                                         // último trozo del SIB2

  // Lo que hace el RRC con un módem, y lo que hace el módem con lo que recibe
  std::map<std::uint16_t, Movil> moviles;
  bool basura = false;                                    // la prueba manda cosas que rompen la conexión: no se mira que se entiendan
  ~Banco() { for (const auto &[r, m] : moviles) EXIGE(basura || !m.malas, "%x no entiende %d PDU", r, m.malas); }
  void baja(std::uint16_t rnti, int n) { mac.enviar(rnti, conexion[rnti], std::vector<std::uint8_t>(std::size_t(n), 0xAA)); }
  void suelta(std::uint16_t rnti) { mac.liberar(rnti, conexion[rnti]); }
  void ack(std::uint16_t rnti, bool si) {
    if (si) moviles[rnti].oye();
    mac.ack(rnti, si);
  }

  void paso() {
    o = mac.cerrar();
    const auto &b = o.bajada;
    if (t % 10 == 0) EXIGE(b.que == NB_MAC_MIB);
    else if (t % 20 == 4) EXIGE(b.que == NB_MAC_SIB1);
    else if (b.que != NB_MAC_NADA) {
      EXIGE(util(t));
      if (b.rnti != 0xFFFF) EXIGE(t > bajada_hasta, "se pisa con lo anterior, que acaba en %lld", (long long)bajada_hasta);
      else si_ini = t;
      const bool uss = b.rnti > 0x100 && b.dci.dci_rep;
      const int rmax = uss ? 4 : 8, r = uss ? 1 << b.dci.dci_rep : 1;
      if (b.que == NB_MAC_DCI_N1 || b.que == NB_MAC_DCI_N0) {
        dci++;
        const Sf k0 = t - b.desde_k0;
        EXIGE(k0 % (uss ? 32 : 8 * c.css_g) == (uss ? 8 : 0), "k0 %lld", (long long)k0);
        bajada_hasta = avanza(t, r);
        int n = 0;
        for (Sf x = k0; x < t; x++) n += util(x);
        EXIGE(n % r == 0 && n < rmax && (!n || si_ini < k0), "no es un candidato: %d desde k0", n);
        if (b.que == NB_MAC_DCI_N1) {
          const Sf x = avanza(bajada_hasta + 5, 1 + (b.dci.retardo <= 4 ? 4 * b.dci.retardo : 1 << b.dci.retardo));
          EXIGE(esperado.emplace(x, std::pair{b.rnti, TBS_DL[b.dci.mcs][b.dci.recurso]}).second);
        }
      } else if (b.que == NB_MAC_DCI_N2) {
        dci++;
        EXIGE(b.rnti == 0xFFFE && !b.desde_k0 && !con_si(t) && 1 << b.dci.dci_rep == c.aviso_rmax);
        aviso_en = t;
        bajada_hasta = avanza_sin_si(t, c.aviso_rmax);
        EXIGE(esperado.emplace(avanza_sin_si(bajada_hasta + 5, 1), std::pair{b.rnti, TBS_DL[b.dci.mcs][b.dci.recurso]}).second);
      } else {
        EXIGE(b.pdu != nullptr);
        if (b.rnti != 0xFFFF) {
          const auto e = esperado.find(t);
          EXIGE(e != esperado.end() && e->second == std::pair(b.rnti, b.bits), "NPDSCH sin su DCI");
          esperado.erase(e);
          const int n = N_SF[b.dci.recurso] << b.dci.rep;
          bajada_hasta = b.rnti == 0xFFFE ? avanza_sin_si(t, n) : avanza(t, n);
          for (int i = 0; b.rnti == 0xFFFE && i < b.pdu[0]; i++) {
            std::uint32_t quien;
            std::memcpy(&quien, b.pdu + 1 + 4 * i, 4);
            EXIGE(escucha(quien, aviso_en), "%x no escucha en %lld", quien, (long long)aviso_en);
            avisados.emplace_back(aviso_en, quien);
          }
          for (int i = 0; i < b.bits / 8; i++) entregados += b.pdu[i];
          if (b.rnti >= RNTI0 && b.rnti < 0xFFFE) moviles[b.rnti].bloque.assign(b.pdu, b.pdu + b.bits / 8);
        }
      }
    }
    if (b.que > NB_MAC_SIB1 && b.rnti > 0x100 && b.rnti < 0xFFFE) {
      EXIGE(!ul_fin.count(b.rnti) || t > ul_fin[b.rnti] + 1, "%x esta transmitiendo", b.rnti);
      dl_fin[b.rnti] = bajada_hasta;
    }
    EXIGE(esperado.empty() || esperado.begin()->first > t || o.bajada.que == NB_MAC_DCI_N1 || o.bajada.que == NB_MAC_DCI_N2, "falta un NPDSCH");
    for (int i = 0; i < o.n_subidas; i++) {
      const auto &s = o.subida[i];
      const Sf ini = t - 3;                               // en el aire
      const int tono = s.ack ? s.dci.ack % 4 : s.dci.tono;
      const int n = s.ack ? 2 : s.bytes == 11 && !s.dci.recurso ? 8 : 8 * N_RU[s.dci.recurso];
      if (tono < 3) EXIGE(ini % 320 >= 20 && ini / 320 == (ini + n - 1) / 320, "sobre el NPRACH");
      else EXIGE(tono == c.tono_apartado);
      EXIGE(!tono_hasta.count(tono) || tono_hasta[tono] < ini, "tono ocupado");
      EXIGE(ini > radio_hasta + 1, "el receptor esta con otra subida");
      EXIGE(!dl_fin.count(s.rnti) || dl_fin[s.rnti] < ini - 1, "%x esta recibiendo", s.rnti);
      ul_fin[s.rnti] = ini + n - 1;
      tono_hasta[tono] = ini + n - 1;
      radio_hasta = std::max(radio_hasta, ini + n - 1);
      subidas.emplace(ini + n - 1 + 4, s);
    }
    mac.abrir(++t);
  }
  void sin_nada(int n) { while (n--) paso(); }

  void msg3(int queda = 0, std::uint16_t rnti = 0x101) {
    moviles.erase(rnti);
    const std::uint8_t p[] = {0, std::uint8_t(queda), 0x22, 0x24, 0x68, 0xAC, 0xF1, 0x34, 0x40, 0, 0};
    mac.bloque(rnti, p);
  }
  // Conecta un módem; deja sin contestar lo que quede
  std::uint16_t yo = 0x101;
  template <class F> void espera(F cond) {
    for (int i = 0; i < 2000; i++) { paso(); if (o.n_subidas && cond(o.subida[0])) return; }
    EXIGE(false, "no llega el turno");
  }
  // Hasta el primer ACK del Msg4, que se deja sin decir
  void hasta_ack() {
    mac.preambulo(7, 0, 0, 0);
    espera([](const auto &s) { return !s.ack && s.bytes == 11; });
    yo = o.subida[0].rnti;
    sin_nada(c.msg3_mcs ? 9 : 33);
    msg3(0, yo);
    espera([](const auto &s) { return s.ack; });
    sin_nada(3);
  }
  void conecta(int nacks = 0) {
    mac.preambulo(7, 0, 0, 0);
    espera([](const auto &s) { return !s.ack && s.bytes == 11; });
    yo = o.subida[0].rnti;
    sin_nada(9);
    msg3(0, yo);
    for (int i = 0; i <= nacks; i++) {
      espera([](const auto &s) { return s.ack; });
      sin_nada(3);
      ack(yo, i == nacks);
    }
  }
};

static void dirigidas(bool mejoras, bool sin_ack) {
  {  // 200 preámbulos sin Msg3: no se quedan los recursos ni crece la lista, y uno normal sigue entrando
    Banco b(mejoras, sin_ack);
    for (int i = 0; i < 200; i++) { b.mac.preambulo(i % 48, i % 3, i, i); b.sin_nada(20); }
    b.sin_nada(3000);
    b.conecta();
  }
  {  // Msg4 rechazado: cinco envíos, o los que quepan mientras el módem espera (1024 ms), y se deja
    Banco b(mejoras, sin_ack);
    b.conecta(mejoras ? 3 : 2);                          // en 768 no: el SIB2 cae entre la DCI y sus datos
    Banco d(mejoras, sin_ack);
    d.mac.preambulo(7, 0, 0, 0);
    int envios = 0;
    for (int i = 0; i < 6000; i++) {
      d.paso();
      if (d.o.n_subidas && d.o.subida[0].bytes == 11) { d.sin_nada(9); d.msg3(); }
      else if (d.o.n_subidas && d.o.subida[0].ack) { envios++; d.sin_nada(3); d.mac.ack(0x101, false); }
    }
    const Sf t = d.t;
    EXIGE(envios == (mejoras ? 5 : 3), "%d envios del Msg4", envios);
  }
  {  // El módem desaparece: 12 repeticiones, un turno cada 5 s y, a los 30 s, aviso y silencio
    Banco b(mejoras, sin_ack);
    const Sf &t = b.t;
    b.conecta();
    perdidos.clear();
    b.sin_nada(25000);
    EXIGE(veces("SUBIDA perdida") == 12, "%d", veces("SUBIDA perdida"));
    EXIGE(perdidos.empty());
    b.sin_nada(12000);
    EXIGE(perdidos == std::vector<std::uint16_t>{b.yo});
    EXIGE(b.dci <= 24, "%ld DCI", b.dci);
    const long antes = b.dci;
    b.sin_nada(100000);
    EXIGE(b.dci == antes && perdidos.size() == 1, "%ld DCI a quien no esta", b.dci - antes);
    b.conecta();                                          // y puede volver
    // Se suelta la conexión y nadie confirma: a los 2 s de enviarlo se da por cerrada
    b.baja(b.yo, 40);
    b.suelta(b.yo);
    b.sin_nada(2300);
    EXIGE(veces("no confirma nada") == 1);
  }
  {  // Oye los bloques pero su RLC no contesta nunca: cinco envíos y la conexión se da por rota, una vez, y se cierra
    Banco b(mejoras, sin_ack);
    const Sf &t = b.t;
    b.conecta();
    perdidos.clear();
    b.baja(b.yo, 40);
    int envios = 0;
    Sf rota = 0;
    const Sf ini = t;
    while (t < ini + 20000 && b.mac.modems()) {
      b.paso();
      envios += !rota && b.o.bajada.que == NB_MAC_DCI_N1;
      if (b.o.n_subidas && b.o.subida[0].ack) { b.sin_nada(3); b.mac.ack(b.yo, true); }
      if (!rota && !perdidos.empty()) rota = t - ini, b.baja(b.yo, 10), b.suelta(b.yo);
    }
    EXIGE(perdidos == std::vector<std::uint16_t>{b.yo} && !b.mac.modems() && envios == 5 && rota > 2500 && rota < 10000, "%d envios, %lld ms", envios, (long long)rota);
  }
  // Se queda sin señal con datos por entregar. Se le manda el bloque siete veces, se le da turno y ya no se insiste. Si vuelve antes
  // de 30 s, lo recibe y la conexión sigue; si no, se le da por perdido
  for (const Sf corte : {5000, 20000, 60000}) {
    Banco b(mejoras, sin_ack);
    const Sf &t = b.t;
    b.conecta();
    perdidos.clear();
    b.baja(b.yo, 40);
    const Sf ini = t;
    long antes = b.dci;
    while (t < ini + 62000) {
      const bool oye = t > ini + corte;
      if (t == ini + corte) antes = b.dci - antes;
      b.paso();
      for (auto x = b.subidas.begin(); x != b.subidas.end() && x->first <= t; x = b.subidas.erase(x))
        if (x->second.ack) b.ack(b.yo, oye && x->second.dci.dci_rep);
        else if (oye) b.mac.bloque(b.yo, b.moviles[b.yo].habla(x->second.bytes, t));
      if (t == ini + corte + 5500 && corte < 30000) EXIGE(b.moviles[b.yo].mensajes == std::vector<int>{40}, "corte de %lld ms", (long long)corte);
    }
    EXIGE(antes <= 7 + 13 + corte / 5000 + 1, "%ld ordenes durante el corte", antes);
    EXIGE(perdidos.size() == (corte > 30000), "corte de %lld ms: %zu", (long long)corte, perdidos.size());
  }
  {  // Callado pero vivo: ni se le da por perdido ni gasta más de un turno por minuto
    Banco b(mejoras, sin_ack);
    const Sf &t = b.t;
    b.conecta();
    perdidos.clear();
    long antes = 0;
    for (int i = 0; i < 360000; i++) {
      if (i == 60000) antes = b.dci;
      b.paso();
      for (auto x = b.subidas.begin(); x != b.subidas.end() && x->first <= t; x = b.subidas.erase(x)) {
        if (x->second.ack) continue;                      // el del Msg4
        std::vector<std::uint8_t> p(x->second.bytes);
        p[0] = 0x1F;
        b.mac.bloque(b.yo, p);
      }
    }
    EXIGE(perdidos.empty() && b.dci - antes >= 4 && b.dci - antes <= 6, "%ld DCI en 5 min", b.dci - antes);
  }
  {  // Liberación confirmada, y sin su estado RLC
    for (const bool llega : {true, false}) {
      Banco b(mejoras, sin_ack);
      const Sf &t = b.t;
      b.conecta();
      b.baja(b.yo, 40);
      b.suelta(b.yo);
      for (int i = 0; i < 3000; i++) {
        b.paso();
        if (!b.o.n_subidas) continue;
        if (b.o.subida[0].ack) { b.sin_nada(3); b.mac.ack(0x101, true); }
        else if (llega) { b.sin_nada(80); const std::uint8_t p[] = {3, 0, 1, 0, 0}; b.mac.bloque(0x101, p); }
      }
      EXIGE(veces(llega ? "confirmada por el modem" : "no llega su estado RLC") == 1);
    }
  }
  {  // Una conexión nueva con el mismo RNTI empieza de cero, y lo que el RRC mandó para la vieja no entra en ella (O47)
    Banco b(mejoras, sin_ack);
    const Sf &t = b.t;
    b.conecta();
    b.baja(b.yo, 40);
    const std::uint32_t vieja = conexion[b.yo];
    b.mac.preambulo(9, 0, 0, 0);
    b.espera([](const auto &s) { return s.bytes == 11; });
    const std::uint16_t otro = b.o.subida[0].rnti;
    b.sin_nada(9);
    b.msg3(0, otro);
    EXIGE(conexion[otro] != vieja);
    b.mac.enviar(otro, vieja, std::vector<std::uint8_t>(20));
    b.mac.liberar(otro, vieja);
    EXIGE(veces("conexion que ya no esta") == 1);
    b.yo = otro;
    b.espera([&](const auto &s) { return s.ack && s.rnti == otro; });
    b.sin_nada(3);
    b.ack(otro, true);
    b.baja(otro, 30);
    for (int i = 0; i < 1000; i++) {
      b.paso();
      for (auto x = b.subidas.begin(); x != b.subidas.end() && x->first <= t; x = b.subidas.erase(x))
        if (x->second.ack) b.ack(x->second.rnti, x->second.rnti == otro);
        else if (x->second.rnti == otro) b.mac.bloque(otro, b.moviles[otro].habla(x->second.bytes, t));
    }
    EXIGE(b.moviles[otro].mensajes == std::vector<int>{30} && !b.moviles[otro].repetidas, "%zu", b.moviles[otro].mensajes.size());
  }
  {  // Acceso de un módem conectado (C-RNTI): concesión en el espacio común con su RNTI; si no hay sitio en 1 s, se olvida
    Banco b(mejoras, sin_ack);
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

// No se oye el ACK del Msg4 (turno_sin_ack): puede que el módem ya esté conectado
static void sin_ack_del_msg4(bool mejoras) {
  const std::uint8_t datos[43] = {0x3D, 0x1F};             // un informe de búfer vacío y relleno
  {  // Lo estaba: usa el turno, se dejan las repeticiones del Msg4 y sigue como uno más
    Banco b(mejoras, true);
    const Sf &t = b.t;
    b.hasta_ack();
    b.mac.ack(b.yo, false);
    int msg4 = 0;
    for (int i = 0; i < 2000 && !(b.o.n_subidas && b.o.subida[0].bytes == 43); i++) {
      b.paso();
      msg4 += b.o.bajada.que == NB_MAC_DCI_N1;
      if (b.o.n_subidas && b.o.subida[0].ack) { b.sin_nada(3); b.mac.ack(b.yo, false); }
    }
    EXIGE(b.o.n_subidas && b.o.subida[0].bytes == 43 && b.o.subida[0].dci.ndi == 1 && b.mac.modems() == 0);
    EXIGE(msg4 == (mejoras ? 4 : 0), "%d Msg4 antes del turno", msg4);   // con 64 ms entre espacios comunes no cabe en medio
    b.sin_nada(83);
    b.mac.bloque(b.yo, datos);
    EXIGE(b.mac.modems() == 1 && veces("estaba conectado") == 1);
    b.baja(b.yo, 40);
    int bajada = 0;
    for (int i = 0; i < 400; i++) {
      b.paso();
      if (b.o.bajada.que == NB_MAC_DCI_N1) { bajada++; EXIGE(b.o.bajada.dci.dci_rep && b.o.bajada.dci.ndi == 1); }
      if (!b.o.n_subidas) continue;
      const auto x = b.o.subida[0];
      b.sin_nada(x.ack ? 3 : 8 * N_RU[x.dci.recurso] + 3);
      if (x.ack) b.ack(b.yo, true);
      else b.mac.bloque(b.yo, b.moviles[b.yo].habla(x.bytes, t));
    }
    EXIGE(bajada == 1, "%d", bajada);
  }
  {  // No lo estaba: los Msg4 salen en las mismas subtramas que sin el ajuste y, cuando contesta, entra
    std::vector<Sf> cuando[2];
    for (const bool ajuste : {false, true}) {
      Banco b(mejoras, ajuste);
      const Sf &t = b.t;
      b.hasta_ack();
      b.mac.ack(b.yo, false);
      for (int i = 0; i < 3000 && !b.mac.modems(); i++) {
        b.paso();
        if (b.o.bajada.que == NB_MAC_DCI_N1) cuando[ajuste].push_back(t);
        if (b.o.n_subidas && b.o.subida[0].ack) { b.sin_nada(3); b.mac.ack(b.yo, cuando[ajuste].size() == 2); }
      }
      EXIGE(b.mac.modems() == 1);
      // Si entre medias hubo turnos que no oyó, el siguiente es el mismo bloque: mismo NDI y mismo tamaño
      const bool hubo = veces("por si esta conectado") > 0;
      b.espera([](const auto &s) { return !s.ack; });
      EXIGE(b.o.subida[0].dci.ndi == 1 && (!hubo || b.o.subida[0].bytes == 43));
      EXIGE(ajuste || !hubo);
    }
    const Sf t = 0;
    EXIGE(cuando[0] == cuando[1] && cuando[0].size() == 2);
  }
  for (const bool ajuste : {false, true}) {   // No usa ninguno de los turnos y vuelve con un preámbulo y su C-RNTI
    Banco b(mejoras, ajuste);
    const Sf &t = b.t;
    b.hasta_ack();
    b.mac.ack(b.yo, false);
    const std::uint16_t era = b.yo;
    long n0 = 0;
    for (int i = 0; i < 4096; i++) {
      b.paso();
      n0 += b.o.bajada.que == NB_MAC_DCI_N0;
      if (b.o.n_subidas && b.o.subida[0].ack) { b.sin_nada(3); b.mac.ack(era, false); }
    }
    EXIGE(n0 == (ajuste ? TURNOS_DUDA : 0), "%ld turnos", n0);
    b.mac.preambulo(9, 0, 0, 0);
    b.espera([](const auto &s) { return s.bytes == 11; });
    EXIGE((b.o.subida[0].rnti != era) == ajuste, "su RNTI se ha dado a otro");
    const std::uint16_t nuevo = b.o.subida[0].rnti;
    b.sin_nada(9);
    const std::uint8_t p[11] = {0x3B, 0x1F, std::uint8_t(era >> 8), std::uint8_t(era), 0, 0};
    b.mac.bloque(nuevo, p);
    bool comun = false;
    for (int i = 0; i < 300; i++) { b.paso(); comun |= b.o.bajada.que == NB_MAC_DCI_N0 && b.o.bajada.rmax == 8 && b.o.bajada.rnti == era; }
    EXIGE(comun == ajuste && b.mac.modems() == ajuste);
  }
  {  // Ni lo uno ni lo otro: se olvida sin molestar al RRC
    Banco b(mejoras, true);
    const Sf &t = b.t;
    b.hasta_ack();
    b.mac.ack(b.yo, false);
    perdidos.clear();
    long n0 = 0;
    for (int i = 0; i < DUDA + 2000; i++) {
      b.paso();
      n0 += b.o.bajada.que == NB_MAC_DCI_N0;
      if (b.o.n_subidas && b.o.subida[0].ack) { b.sin_nada(3); b.mac.ack(b.yo, false); }
    }
    EXIGE(n0 == TURNOS_DUDA && perdidos.empty() && veces("se olvida") == 1 && b.mac.modems() == 0, "%ld turnos", n0);
    const std::uint16_t era = b.yo;
    b.conecta();
    EXIGE(b.yo == era);                                   // y su RNTI vuelve a estar libre
  }
  {  // Muchos en duda: no se quedan los RNTI
    Banco b(mejoras, true);
    std::set<std::uint16_t> dados;
    for (int i = 0; i < 60000; i++) {
      if (b.t % 320 == 16) for (int k = 0; k < 4; k++) b.mac.preambulo(k, 0, int(b.t / 10) % 1024, 0);
      b.paso();
      for (auto x = b.subidas.begin(); x != b.subidas.end() && x->first <= b.t; x = b.subidas.erase(x)) {
        if (x->second.ack) b.mac.ack(x->second.rnti, false);
        else if (x->second.bytes == 11) { dados.insert(x->second.rnti); b.msg3(0, x->second.rnti); }
      }
    }
    b.sin_nada(1200);
    b.conecta();
    const Sf t = b.t;
    EXIGE(b.mac.modems() == 1 && dados.size() > 8, "%zu RNTI", dados.size());
  }
}

// Módem conectado que contesta a todo. Tras 10 s sin datos se pide que lo liberen, y otra vez si sigue ahí
static void inactividad() {
  auto c = config(false, false);
  c.inactividad = 10000;
  // Lo que pasa durante los cinco primeros segundos. CALLA: manda datos y no se le vuelve a oír en quince, así que no se sabe si
  // tiene más; hasta que conteste que no, no se duerme
  enum { NADA, SU_ESTADO, SUS_DATOS, TIENE_MAS, CALLA, DATOS };
  for (const int que : {NADA, SU_ESTADO, SUS_DATOS, TIENE_MAS, CALLA, DATOS}) {
    Banco b(c);
    b.conecta();
    inactivos.clear();
    const Sf &t = b.t;
    const Sf ini = t;
    std::vector<Sf> cuando;
    while (t < ini + 40000) {
      if (que == DATOS && t < ini + 5000 && t % 500 == 0) b.baja(b.yo, 40);
      if (t == ini + (que == CALLA ? 30000 : 22000)) b.suelta(b.yo);   // y al final, la orden del MME
      b.paso();
      for (auto x = b.subidas.begin(); x != b.subidas.end() && x->first <= t; x = b.subidas.erase(x)) {
        if (que == CALLA && t > ini + 5000 && t < ini + 20000) continue;
        if (x->second.ack) { b.ack(b.yo, true); continue; }
        if (que == DATOS) { b.mac.bloque(b.yo, b.moviles[b.yo].habla(x->second.bytes, t)); continue; }
        std::vector<std::uint8_t> p(x->second.bytes);
        p[0] = 0x1F;                                                  // relleno
        if (t < ini + 5000 && que == TIENE_MAS) p[0] = 0x3D, p[1] = 0x1F, p[2] = 10;   // un BSR
        if (t < ini + 5000 && (que == SU_ESTADO || que == SUS_DATOS || que == CALLA)) {
          const std::uint8_t pdu[] = {0x20 | 3, 4, 0x1F, std::uint8_t(que == SU_ESTADO ? 0 : 0x80), 0, 0, 0};
          std::copy(std::begin(pdu), std::end(pdu), p.begin());
        }
        b.mac.bloque(b.yo, p);
      }
      if (inactivos.size() > cuando.size()) cuando.push_back(t - ini);
    }
    const bool cuentan = que == SUS_DATOS || que == TIENE_MAS || que == CALLA || que == DATOS;
    const Sf desde = que == CALLA ? 20000 : cuentan ? 14000 : 10000, hasta = que == CALLA ? 25300 : desde + (cuentan ? 1300 : 300);
    EXIGE(cuando.size() == (cuentan ? 1 : 2) && cuando[0] >= desde && cuando[0] < hasta, "caso %d: %zu veces, a los %lld",
          que, cuando.size(), cuando.empty() ? -1 : (long long)cuando[0]);
    EXIGE(b.mac.modems() == 0);
  }
}

// Avisos a módems dormidos (paging)
static void dormidos(int rmax) {
  auto c = config(false, false);
  c.aviso_rmax = rmax;
  {  // Los 1024 índices: cada uno, una vez, donde escucha (lo mira el juez) y sin perder su ciclo
    Banco b(c);
    for (int i = 0; i < 64; i++) {
      b.sin_nada(37 * i % 1000);
      const Sf &t = b.t;
      const Sf antes = t;
      b.avisados.clear();
      for (int k = 0; k < 16; k++) b.mac.avisar(dormido(i * 16 + k, 16 * k + i % 16 + 256 * (i / 16)));   // separados 160 ms
      b.sin_nada(2560 + 100);
      std::set<std::uint32_t> quienes;
      for (const auto &[cuando, quien] : b.avisados) { quienes.insert(quien); EXIGE(cuando <= antes + 2560 + 20); }
      EXIGE(b.avisados.size() == 16 && quienes.size() == 16, "%zu avisos a %zu", b.avisados.size(), quienes.size());
    }
  }
  {  // Llenos: 64 a la vez, muchos en tramas seguidas. Los que chocan salen en los ciclos siguientes
    Banco b(c);
    const Sf &t = b.t;
    for (int k = 0; k < 64; k++) b.mac.avisar(dormido(k, 163 * k % 1024));
    b.sin_nada(10 * 2560);
    std::map<Sf, int> ciclos;
    for (const auto &[cuando, quien] : b.avisados) ciclos[cuando / 2560]++;
    EXIGE(b.avisados.size() == 64, "%zu", b.avisados.size());
    std::printf("64 avisos a la vez, DCI repetida %d: %d en el primer ciclo, %zu ciclos en total\n", rmax, ciclos.begin()->second, ciclos.size());
  }
  {  // Con un SIB o una señal de sincronía en su sitio, dos vecinos pueden acabar en la misma subtrama: un mensaje para los dos
    Banco b(c);
    const Sf &t = b.t;
    int juntos = 0;
    for (int i = 0; i < 255; i++) {
      b.sin_nada(int((10 * i - 100 - t % 2560 + 2 * 2560) % 2560));   // cien subtramas antes de la trama del primero
      b.avisados.clear();
      b.mac.avisar(dormido(0, i));
      b.mac.avisar(dormido(1, i + 1));
      b.sin_nada(2 * 2560);
      EXIGE(b.avisados.size() == 2);
      const bool misma = b.escucha(std::uint32_t(i), b.avisados[1].first);
      EXIGE(misma == (b.avisados[0].first == b.avisados[1].first), "indice %d", i);
      juntos += misma;
    }
    EXIGE(juntos == 16, "%d parejas", juntos);              // las de las 16 tramas con SIB de cada ciclo
  }
  {  // El MME repite: antes de salir, un aviso basta; después, otro en el ciclo siguiente
    Banco b(c);
    const Sf &t = b.t;
    const auto x = dormido(7, 700);
    for (int k = 0; k < 3; k++) { b.mac.avisar(x); b.sin_nada(100); }
    b.sin_nada(2560);
    EXIGE(b.avisados.size() == 1);
    b.mac.avisar(x);
    b.sin_nada(2560);
    EXIGE(b.avisados.size() == 2 && b.avisados[1].first - b.avisados[0].first == 2560);
    b.sin_nada(6000);
    EXIGE(b.avisados.size() == 2);
  }
  {  // Cuarenta con la misma ocasión: quince por mensaje y ciclo. Y de los que no caben en la espera, se dice
    Banco b(c);
    const Sf &t = b.t;
    for (int k = 0; k < 40; k++) b.mac.avisar(dormido(k, 100 + 256 * (k % 4)));
    b.sin_nada(4 * 2560);
    std::map<Sf, int> tandas;
    for (const auto &[cuando, quien] : b.avisados) tandas[cuando]++;
    EXIGE(tandas.size() == 3 && tandas.begin()->second == 15 && tandas.rbegin()->second == 10, "%zu tandas", tandas.size());
    for (int k = 0; k < 100; k++) b.mac.avisar(dormido(k, k));
    EXIGE(veces("se descarta uno") == 100 - MAX_AVISOS);
  }
}

// La cola entre hilos: S1AP avisa mientras la radio da vueltas. Todos salen o se dan por descartados, y ninguno dos veces
static void cola_de_avisos() {
  static int descartes;
  std::vector<std::uint32_t> salen;
  auto e = ENTORNO;
  e.registro = [](const char *s) { descartes += std::string_view(s).ends_with("se descarta uno"); };
  const auto c = config(false, false);
  nb_mac_iniciar(&c, &e);
  constexpr int CUANTOS = 100000;
  std::atomic<bool> acabado{false};
  std::thread s1ap([&] {
    for (int k = 0; k < CUANTOS;) {
      const auto a = dormido(k, k * 37 % 1024);
      if (nb_mac_avisar(&a) == 0) k++;
    }
    acabado = true;
  });
  std::uint32_t t = 0;
  const auto vueltas = [&](int n) {
    while (n--) {
      nb_mac_abrir(t++);
      const auto &b = nb_mac_cerrar()->bajada;
      if (b.que != NB_MAC_DATOS || b.rnti != 0xFFFE) continue;
      const auto antes = salen.size();
      salen.resize(antes + b.pdu[0]);
      std::memcpy(&salen[antes], b.pdu + 1, 4u * b.pdu[0]);
    }
  };
  while (!acabado) vueltas(1);
  s1ap.join();
  vueltas(10 * 2560);
  std::ranges::sort(salen);
  EXIGE(salen.size() >= 64 && int(salen.size()) + descartes == CUANTOS && std::ranges::adjacent_find(salen) == salen.end(), "%zu y %d", salen.size(), descartes);
}

// La cola por dentro: pequeña, para que se llene y dé la vuelta muchas veces. Sale todo y en orden
static void la_cola() {
  static Cola<int, 8> q;
  constexpr int CUANTOS = 1000000;
  std::thread otro([] { for (int k = 0; k < CUANTOS;) k += q.mete([=](int &x) { x = k; }); });
  int va = 0;
  const Sf t = 0;
  while (va < CUANTOS) q.vacia([&](int x) { EXIGE(x == va, "sale %d y tocaba %d", x, va); va++; });
  otro.join();
}

// Varios módems que aparecen a la vez, cada uno con sus datos en los dos sentidos. Con sin_ack, uno de cada tres ACK del
// Msg4 no se oye. Con llamadas, además, un aviso a algún dormido cada tantas subtramas
// Devuelve lo que tardan en estar todos conectados y, después, cuánto espera de media cada uno sus datos de bajada
static std::pair<double, double> varios(bool mejoras, int n, int por_nprach, bool sin_ack, int llamadas = 0, Sf inicio = 4) {
  Banco b(mejoras, sin_ack, inicio);
  const Sf &t = b.t;
  struct M { std::uint16_t rnti = 0; bool conectado = false; Sf desde = 0, espera = 0, servido = 0; int sordo = 2; };
  std::vector<M> ms(n);
  std::map<std::uint16_t, int> de;
  std::map<std::uint16_t, Sf> rars;
  Sf todos = 0;
  int repite = 0, uno_de_tres = 0, llamados = 0;
  const int suelta = 60000;                               // y al final se suelta a todos a la vez: a cada uno le llega su orden, a la tercera
  for (int i = 0; i < suelta + 20000; i++) {
    if (i == suelta) {
      EXIGE(todos && b.mac.modems() == n, "conectados %d de %d", b.mac.modems(), n);
      for (const M &m : ms) EXIGE(m.servido, "%x sin sus datos", m.rnti);
    }
    if (t % 320 == 16)                                    // quien no tiene RAR lo intenta otra vez, unos pocos en cada NPRACH
      for (int k = 0, tanda = int(t / 320), van = 0; k < n && van < por_nprach; k++)
        if (const int j = (k + tanda) % n; !ms[j].rnti && t > ms[j].espera) { b.mac.preambulo(j, 0, int(t / 10) % 1024, 0); ms[j].espera = t + 512; van++; }
    for (auto &m : ms)                                    // sin Msg4 a tiempo: vuelve a empezar
      if (m.rnti && !m.conectado && t > m.desde + 1100) { de.erase(m.rnti); m.rnti = 0; repite++; }
    if (todos && t == todos + 1000) for (auto &m : ms) b.baja(m.rnti, 100);
    if (llamadas && i % llamadas == 0 && i < 50000) { b.mac.avisar(dormido(llamados, llamados * 101 % 1024)); llamados++; }
    if (i == suelta) for (auto &m : ms) b.baja(m.rnti, 30), b.suelta(m.rnti);
    b.paso();
    const auto &x = b.o.bajada;
    if (x.que == NB_MAC_DATOS && x.rnti < 0x101) {        // las respuestas que lleve el RAR
      int cuantas = 1;
      while (x.pdu[cuantas - 1] & 0x80) cuantas++;
      EXIGE(7 * cuantas <= x.bits / 8, "%d respuestas en %d bits", cuantas, x.bits);
      for (int k = 0; k < cuantas; k++) {
        const int m = x.pdu[k] & 0x3F;
        const std::uint8_t *q = x.pdu + cuantas + 6 * k;
        const std::uint16_t r = q[4] << 8 | q[5];
        if (ms[m].rnti) continue;
        EXIGE(!de.count(r), "RNTI %x repetido", r);
        ms[m].rnti = r;
        ms[m].desde = t;
        de[r] = m;
      }
      EXIGE(rars.emplace(x.rnti, t).second || t > rars[x.rnti] + b.c.css_rmax[0] * b.c.css_g / 2, "dos RAR seguidos con el mismo RA-RNTI");
      rars[x.rnti] = t;
    }
    for (auto s = b.subidas.begin(); s != b.subidas.end() && s->first <= t; s = b.subidas.erase(s)) {
      const auto &u = s->second;
      if (!de.count(u.rnti)) continue;
      M &m = ms[de[u.rnti]];
      if (u.ack) {
        // El Msg4 (su DCI va sin repetir en el espacio común) solo lo contesta quien aún no está conectado
        const bool del_msg4 = !u.dci.dci_rep;
        b.ack(u.rnti, del_msg4 ? !m.conectado && !(sin_ack && uno_de_tres++ % 3 == 0) : i < suelta || m.sordo-- <= 0);
        m.conectado = true;
        if (!m.servido && b.moviles[u.rnti].mensajes.size() == 1) m.servido = t - todos - 1000;
      }
      else if (!m.conectado) b.msg3(0, u.rnti);
      else b.mac.bloque(u.rnti, b.moviles[u.rnti].habla(u.bytes, t));
    }
    if (!todos && std::ranges::all_of(ms, &M::conectado)) todos = t;
  }
  EXIGE(b.mac.modems() == 0 && veces("confirmada por el modem") == n, "quedan %d", b.mac.modems());
  EXIGE(!sin_ack || veces("estaba conectado") > 0);
  EXIGE(int(b.avisados.size()) == llamados, "%zu avisos de %d", b.avisados.size(), llamados);
  double espera = 0;
  for (const M &m : ms) espera += double(m.servido) / n;
  if (inicio == 4) std::printf("%2d modems, %d por NPRACH (%s%s%s): todos conectados en %.1f s, %d accesos repetidos\n", n, por_nprach, mejoras ? "con las mejoras" : "como en campo", sin_ack ? ", se pierden ACK" : "",
              llamadas ? ", con avisos" : "", todos / 1000.0, repite);
  return {double(todos - inicio), espera};
}

// La celda llena (O50): a N módems dormidos les llega un ping a la vez. Cada uno oye su aviso, entra, contesta, recibe el ping y lo
// devuelve. Si el turno tarda, el RLC de cada lado repite lo que no le han confirmado, y el módem que lleva 4 s con algo que decir
// vuelve a entrar. Eso puede acabar ocupando la celda entera
class Avalancha {
 public:
  int contestan = 0, repetidas = 0, vuelven = 0;
  double media = 0, ultimo = 0;                           // lo que tarda un ping, en ms desde que salió

  Avalancha(const nb_mac_config_t &c, int n, unsigned semilla) : b(c), g(semilla), ms(n) {
    for (M &m : ms) m.plazo = 40 + g() % 2560;            // cuándo ha oído su aviso
    while (t < 60000 && !std::ranges::all_of(ms, [](const M &m) { return m.contestado || m.estado == FUERA; })) subtrama();
    for (const M &m : ms) if (m.contestado) contestan++, media += double(m.contestado), ultimo = std::max(ultimo, double(m.contestado));
    for (const auto &[r, m] : b.moviles) repetidas += m.repetidas;
    media /= std::max(contestan, 1);
  }

 private:
  static constexpr int MSG5 = 38, PING = 108, VUELTA = 98, MME = 30;   // bytes, y ms que tarda la red
  enum Estado { DUERME, RAR, MSG3, MSG4, CONTENCION, DENTRO, FUERA };
  struct M {
    Estado estado = DUERME;
    bool conectado = false, habla = false, oye = false;   // ha oído una orden para él
    std::uint16_t rnti = 0, provisional = 0, ra = 0;
    int tono = 0, ndi = -1, intentos = 0;
    Sf plazo = 0, sr = -1, llama = 0, contestado = 0;   // cuándo se le manda el ping, y cuándo ha vuelto
  };
  void a_entrar(M &m) {
    m.estado = ++m.intentos > 10 ? FUERA : DUERME;
    m.plazo = t;
    m.habla = m.oye = false;
  }
  // El que escucha con ese RNTI: el provisional mientras entra, o el suyo si no ha salido a pedir turno
  M *de(std::uint16_t r) {
    const auto i = std::ranges::find_if(ms, [&](const M &m) {
      return m.estado == MSG3 || m.estado == MSG4 ? m.provisional == r : (m.estado == DENTRO || m.estado == CONTENCION) && m.rnti == r; });
    return i == ms.end() ? nullptr : &*i;
  }
  void subtrama() {
    if (t % 320 == 16) {
      const int sfn = int(t / 10) % 1024;
      std::set<int> tonos;
      for (M &m : ms)
        if (m.estado == DUERME && t > m.plazo) {
          m.estado = RAR, m.plazo = t + 552, m.ra = std::uint16_t((sfn >> 2) + 1), m.tono = g() % 12;
          if (tonos.insert(m.tono).second) b.mac.preambulo(m.tono, 0, sfn, 0), b.mac.acceso_en_curso();
          else m.tono = -1;                               // dos en el mismo: gana el primero
        }
    }
    for (M &m : ms) {
      if (m.estado >= RAR && m.estado <= CONTENCION && t > m.plazo) a_entrar(m);
      if (!m.conectado) continue;
      if (const auto &han = subidos[m.rnti]; !m.llama && han.size() == 1) m.llama = t + MME;
      else if (m.llama == t) b.baja(m.rnti, PING);
      else if (han.size() == 2 && !m.contestado) {
        EXIGE((han == std::vector<int>{MSG5, VUELTA}));
        m.contestado = t;
      }
      Movil &x = b.moviles[m.rnti];
      if (m.estado != DENTRO) continue;
      x.rlc.plazos(t);
      if (!x.rlc.datos() && !x.rlc.debe_estado()) m.sr = -1;
      else if (m.sr < 0) m.sr = t + 4096;
      else if (t >= m.sr) m.sr = -1, m.intentos = 0, vuelven++, a_entrar(m);
    }
    b.paso();
    baja(b.o.bajada);
    for (auto s = b.subidas.begin(); s != b.subidas.end() && s->first <= t; s = b.subidas.erase(s)) sube(s->second);
  }
  void baja(const nb_mac_bajada_t &x) {
    if (x.que == NB_MAC_DATOS && x.rnti < RNTI0) {        // las respuestas que lleve el RAR
      int n = 1;
      while (x.pdu[n - 1] & 0x80) n++;
      for (int k = 0; k < n; k++)
        for (M &m : ms)
          if (m.estado == RAR && m.ra == x.rnti && m.tono == (x.pdu[k] & 0x3F))
            m.provisional = std::uint16_t(x.pdu[n + 6 * k + 4] << 8 | x.pdu[n + 6 * k + 5]), m.estado = MSG3, m.plazo = t + 200;
      return;
    }
    M *m = x.rnti < 0xFFFE ? de(x.rnti) : nullptr;
    if (!m || (x.que != NB_MAC_DCI_N1 && x.que != NB_MAC_DCI_N0 && x.que != NB_MAC_DATOS)) return;
    if (x.que == NB_MAC_DCI_N1) m->oye = m->estado == MSG4 || m->estado == DENTRO;
    else if (x.que == NB_MAC_DCI_N0) {
      if (m->estado == CONTENCION ? !x.rmax || x.dci.ndi == m->ndi : m->estado != DENTRO || x.rmax) return;
      m->estado = DENTRO, m->habla = true, m->ndi = x.dci.ndi, m->sr = -1;
    } else if (m->oye && m->estado == MSG4) {
      m->estado = DENTRO, m->conectado = true, m->rnti = m->provisional;
      m->ndi = -1, m->sr = -1;
    }
  }
  void sube(const nb_mac_subida_t &s) {
    M *m = de(s.rnti);
    if (s.ack) {
      const bool si = m && std::exchange(m->oye, false);
      Movil &x = b.moviles[s.rnti];
      const std::size_t antes = x.mensajes.size();
      b.ack(s.rnti, si);
      if (x.mensajes.size() > antes) x.dice(VUELTA);
      return;
    }
    if (!m) return;
    if (m->estado == MSG3) {
      if (!m->conectado) b.msg3(10, s.rnti), b.moviles[s.rnti].dice(MSG5);
      else {
        const std::uint8_t p[11] = {0x3B, 0x1F, std::uint8_t(m->rnti >> 8), std::uint8_t(m->rnti)};
        b.ul_fin.erase(m->rnti);
        b.mac.bloque(s.rnti, p);
      }
      m->estado = m->conectado ? CONTENCION : MSG4;
      m->plazo = t + 1024;
    } else if (std::exchange(m->habla, false)) {
      b.mac.bloque(s.rnti, b.moviles[m->rnti].habla(s.bytes, t));
    }
  }

  Banco b;
  const Sf &t = b.t;
  std::mt19937 g;
  std::vector<M> ms;
};
static void avalanchas(int veces) {
  for (const bool m : {false, true}) for (const int n : {1, 4, 8, 12, 20, 32, 48}) {
    double contestan = 0, media = 0, ultimo = 0, repetidas = 0, vuelven = 0;
    for (int k = 0; k < veces; k++) {
      const Avalancha a(config(m, false), n, k);
      contestan += a.contestan, media += a.media, ultimo += a.ultimo, repetidas += a.repetidas, vuelven += a.vuelven;
    }
    std::printf("%s, %2d modems: contestan el %5.1f %%, en %4.1f s de media; el ultimo, a los %4.1f. Repeticiones del RLC %.1f, vuelven a entrar %.1f\n",
                m ? "con las mejoras" : "como en campo  ", n, 100 * contestan / n / veces, media / veces / 1000, ultimo / veces / 1000, repetidas / veces, vuelven / veces);
  }
}

// Lo que estorban los avisos a los demás (docs/paging.md): la media de muchos comienzos distintos y su error típico
static void molestia(int comienzos) {
  for (const bool m : {false, true}) for (const int n : {4, 16}) for (const int cada : {0, 2560, 640, 160}) {
    double s[2] = {}, s2[2] = {};
    for (int k = 0; k < comienzos; k++) {
      const auto [a, d] = varios(m, n, 4, false, cada, 101 + 97 * k);
      s[0] += a, s2[0] += a * a, s[1] += d, s2[1] += d * d;
    }
    std::printf("%s, %2d modems, %s: ", m ? "con las mejoras" : "como en campo  ", n, cada ? ("un aviso cada " + std::to_string(cada) + " ms").c_str() : "sin avisos");
    for (int i = 0; i < 2; i++) {
      const double x = s[i] / comienzos;
      std::printf("%s %.0f +- %.0f ms", i ? ", datos" : "conectan", x, std::sqrt((s2[i] / comienzos - x * x) / comienzos));
    }
    std::puts("");
  }
}

// Cualquier cosa en cualquier momento
static long azar(bool mejoras, bool sin_ack, unsigned semilla, long n) {
  std::mt19937 g(semilla);
  const auto uno_de = [&](int k) { return int(g() % k) == 0; };
  Banco b(mejoras, sin_ack, semilla % 2 ? 4 : 10485760 - 5000);
  b.basura = true;
  std::vector<std::uint8_t> p;
  for (long i = 0; i < n; i++) {
    if (uno_de(300)) b.mac.avisar(dormido(g() % 1000, g() % 1024));
    if (uno_de(700)) b.mac.preambulo(g() % 48, uno_de(8) ? g() % 3 : 0, g() % 1024, g() % 4096);
    if (uno_de(900)) b.mac.ack(uno_de(5) ? g() : 0x101 + g() % 4, g() % 2);
    if (uno_de(500)) b.baja(std::uint16_t(0x101 + g() % 5), 1 + int(g() % 300));
    if (uno_de(5000)) b.suelta(std::uint16_t(0x101 + g() % 5));
    for (; !perdidos.empty(); perdidos.pop_back()) b.baja(perdidos.back(), 10), b.suelta(perdidos.back());
    for (auto x = b.subidas.begin(); x != b.subidas.end() && x->first <= b.t; x = b.subidas.erase(x)) {
      const auto &s = x->second;
      if (uno_de(6)) continue;                            // perdida
      if (s.ack) b.ack(s.rnti, !uno_de(5));
      else if (s.bytes != 11 && uno_de(2)) b.mac.bloque(s.rnti, b.moviles[s.rnti].habla(s.bytes, b.t));
      else if (s.bytes == 11 && !uno_de(4)) b.msg3(g() % 16, s.rnti);
      else {
        p.resize(s.bytes);
        for (auto &y : p) y = g();
        if (uno_de(2)) { p[0] = 0x3D; p[1] = 3; p[2] = g() % 64; }     // BSR y datos
        if (uno_de(5)) { p[0] = 0x3B; p[1] = 0x1F; p[2] = 1; p[3] = 1 + g() % 6; b.ul_fin.erase(0x100 + p[3]); }  // C-RNTI: deja lo que tuviera
        b.mac.bloque(s.rnti, p);
      }
      if (uno_de(3)) b.mac.medida(s.rnti, int(g() % 40) - 5, !uno_de(6));
    }
    b.paso();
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
  if (argc > 2 && std::string_view(argv[1]) == "molestia") return molestia(std::atoi(argv[2])), 0;
  if (argc > 2 && std::string_view(argv[1]) == "avalancha") return avalanchas(std::atoi(argv[2])), 0;
  const long n = argc > 1 ? std::atol(argv[1]) : 300000;
  inactividad();
  for (const int r : {1, 2, 4, 8}) dormidos(r);
  la_cola();
  cola_de_avisos();
  for (const bool m : {false, true}) {
    sin_ack_del_msg4(m);
    for (const bool s : {false, true}) {
      dirigidas(m, s);
      for (const int n : {2, 8, 20}) for (const int k : {1, 4}) varios(m, n, k, s);
    }
    varios(m, 8, 4, false, 250);
    for (const int n : {1, 8, 20}) for (const unsigned s : {1, 2, 3, 4, 5}) {
      const Avalancha a(config(m, false), n, s);
      const Sf t = 0;
      EXIGE(a.contestan == n && !a.repetidas && !a.vuelven, "%d de %d, %d repeticiones, %d vuelven a entrar", a.contestan, n, a.repetidas, a.vuelven);
    }
  }
  long dci = 0;
  for (unsigned s = 0; s < 8; s++) dci += azar(s & 2, s & 4, s, n / 8);
  std::printf("MAC PASS: %ld subtramas al azar con %ld DCI, %ld cabeceras de %ld con contenido\n", n / 8 * 8, dci, cabeceras(n), n);
}
