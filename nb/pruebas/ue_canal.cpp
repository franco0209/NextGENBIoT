// Comprueba lo que el UE simulado usa cuando hay canal, sin eNB ni radio: el receptor de bajada (nb/sim/ue_receptor.hpp)
// contra el transmisor real del eNB (nb/phy/dl), con ruido, y el RLC (nb/sim/ue_rlc.hpp) contra sí mismo, con pérdidas.
//   g++ -std=c++20 -O3 -march=haswell -Wall -Wextra -pthread nb/pruebas/ue_canal.cpp -o /tmp/ue_canal && /tmp/ue_canal
// Con «curvas», en vez de comprobar imprime el tanto por ciento perdido de cada canal según la SNR: es el límite del propio
// UE, y hace falta para saber qué parte de lo que se mide en el lazo entero no es del eNB.
#include <cstdio>
#include <cstring>
#include <future>
#include <random>
#include <vector>
#include "../phy/dl/transmisor.hpp"
#include "../sim/ue_receptor.hpp"
#include "../sim/ue_rlc.hpp"

namespace {

// Un canal de la bajada, tal como lo manda el MAC: la DCI y, 5 subtramas después, su NPDSCH
struct caso {
  const char *nombre;
  int rmax, g, desplaza, campo;                        // espacio de búsqueda y repeticiones de la DCI
  int n_sf, n_rep, tbs;
};
constexpr caso RAR{"RAR", 16, 16, 0, 0, 1, 1, 56}, MSG4{"Msg4", 16, 16, 0, 0, 2, 1, 144}, CORTO{"datos cortos", 4, 8, 8, 2, 2, 4, 120},
    LARGO{"datos de 680", 4, 8, 8, 2, 10, 4, 680};

struct cuenta { int n = 0, dci = 0, bloque = 0, falsas = 0; };   // cuántos se probaron, cuántos se perdieron y DCI inventadas

// OFDM solo de lo que hace falta: la rejilla del PRB ancla con la fase que el demodulador espera
std::vector<int16_t> modular(const nb::sim::celda_dl &c, const std::vector<int32_t> &lte) {
  thread_local std::vector<std::complex<float>> e;
  if (int(e.size()) != c.fft) {
    e.resize(size_t(c.fft));
    for (int n = 0; n < c.fft; n++) e[size_t(n)] = std::polar(1.f, float(2 * std::numbers::pi * n / c.fft));
  }
  std::vector<int16_t> iq;
  iq.reserve(size_t(30 * c.fft));
  std::vector<std::complex<float>> x(static_cast<size_t>(c.fft));
  for (int l = 0; l < 14; l++) {
    std::fill(x.begin(), x.end(), std::complex<float>{});
    for (int k = 0; k < 12; k++) {
      const int f = c.inicio + k;
      int16_t v[2];
      std::memcpy(v, &lte[size_t(l * c.fft + f)], 4);
      if (!v[0] && !v[1]) continue;
      const std::complex<float> z(v[0], v[1]);
      for (int n = 0; n < c.fft; n++) x[size_t(n)] += z * e[size_t(f * n & (c.fft - 1))];
    }
    const int cp = l % 7 == 0 ? c.cp0 : c.cp;
    for (int n = -cp; n < c.fft; n++) {
      const auto z = x[size_t((n + c.fft) & (c.fft - 1))] / 8.f;
      iq.push_back(int16_t(std::lrint(z.real())));
      iq.push_back(int16_t(std::lrint(z.imag())));
    }
  }
  return iq;
}

cuenta probar(const caso &k, double snr, int cuantos, int envios, double doppler, unsigned semilla) {
  const nb::sim::celda_dl c = nb::sim::celda_dl::de(6, 5, 0);
  nb::dl::transmisor tx;
  nb_dl_celda_t cel{};
  cel.modo = 3; cel.amp = 1024; cel.n_rb = 6; cel.prb = 5; cel.fft = c.fft; cel.cp0 = c.cp0; cel.cp = c.cp; cel.escala = 1; cel.rel13_5 = 1;
  if (!tx.configurar(cel)) return {};
  std::mt19937 azar(semilla);
  std::vector<uint8_t> sib1(85), sib23(85), tb(size_t(k.tbs / 8));
  for (auto *v : {&sib1, &sib23}) for (auto &b : *v) b = uint8_t(azar());
  tx.sib1(sib1.data(), 680, 10);
  nb::sim::canal_ue canal;
  canal.activo = true;
  canal.snr_dl = snr;
  canal.doppler = doppler;
  canal.semilla = semilla;
  nb::sim::receptor_con_ruido rx(c, 10, canal);
  const uint16_t rnti = 0x0101;
  const int r = nb::sim::r_de_dci(k.campo, k.rmax), T = k.rmax * k.g;
  const nb::sim::busqueda b{rnti, k.rmax, T, k.desplaza};
  std::vector<int32_t> lte(size_t(14 * c.fft));
  cuenta q;
  uint8_t dci[3];
  long datos_en = -1, fin_dci = -1;
  int quedan_dci = 0, envio = 0;
  bool oida = false, recibido = false;
  auto nueva = [&](long t) {                            // otra DCI en el próximo espacio de búsqueda sin SI cerca
    if ((t - k.desplaza) % T || quedan_dci || datos_en >= 0) return;
    for (long u = t; u < t + 90; u++) if (u / 10 % 64 < 16 && u / 10 % 4 == 1) return;
    if (envio == 0) {
      for (auto &x : tb) x = uint8_t(azar());
      recibido = false;
      q.n++;
    }
    dci[0] = uint8_t(0x80 | (azar() & 0x3F)); dci[1] = uint8_t(azar()); dci[2] = uint8_t((azar() & 0xF8) | (k.campo << 1));
    tx.dci(rnti, dci, 23, r, 0);
    quedan_dci = r;
    oida = false;
  };
  for (long t = 0; q.n <= cuantos && t < 4000000; t++) {
    if (t % 640 >= 10 && t % 640 < 170 && (t % 640 - 10) % 40 == 0) tx.sib23(sib23.data(), 680, 8);
    nueva(t);
    if (t == datos_en) tx.npdsch(NB_DL_DATOS, rnti, tb.data(), k.tbs, k.n_sf, k.n_rep);
    std::memset(lte.data(), 0, lte.size() * 4);
    tx.subtrama(int(t / 10 % 1024), int(t % 10), nullptr, lte.data());
    const std::vector<int16_t> iq = modular(c, lte);
    if (rx.util(t) && quedan_dci && --quedan_dci == 0) fin_dci = t, datos_en = t + 5;
    if (const auto d = rx.subtrama(t, iq.data(), b, false)) {
      const uint32_t esperado = (uint32_t(dci[0]) << 15) | (uint32_t(dci[1]) << 7) | (dci[2] >> 1);
      if (d->dci.bits == esperado && d->fin == fin_dci) oida = true;
      else q.falsas++, rx.cancelar();
    }
    if (t == fin_dci) {
      if (!oida) q.dci++;
      rx.esperar(rnti, t, 0, k.n_sf, k.n_rep, k.tbs, envio > 0);   // el NPDSCH se mide aparte: como si la DCI se hubiera oído
    }
    if (const auto x = rx.npdsch()) {
      if (x->ok && x->tb != tb) q.falsas++;
      recibido |= x->ok;
      datos_en = -1;
      if (recibido || ++envio == envios) {
        q.bloque += !recibido;
        envio = 0;
      }
    }
  }
  q.n--;
  return q;
}

// Dos RLC enfrentados por turnos: bloques de tamaño al azar, y se pierde uno de cada tantos en cada sentido
bool rlc(unsigned semilla, double pierde, int intentos, std::string &por_que) {
  std::mt19937 g(semilla);
  auto u = [&] { return std::uniform_real_distribution<double>(0, 1)(g); };
  nb::sim::rlc_am a(intentos), b(intentos);
  std::vector<std::vector<uint8_t>> ida, vuelta, llega_b, llega_a;
  size_t confirmados = 0;
  for (int i = 0; i < 6; i++) {
    for (auto *v : {&ida, &vuelta}) {
      v->emplace_back(size_t(1 + g() % 700));
      for (auto &x : v->back()) x = uint8_t(g());
    }
    a.enviar(ida.back(), i);
    b.enviar(vuelta.back(), i);
  }
  for (long t = 0; t < 400000; t += 40) {
    for (int lado = 0; lado < 2; lado++) {
      auto &yo = lado ? b : a, &otro = lado ? a : b;
      auto &llega = lado ? llega_a : llega_b;
      yo.plazos(t);
      const size_t sitio = 8 + g() % 118;
      const bool perdido = u() < pierde;                // el bloque entero, con las dos PDU
      size_t queda = sitio;
      for (int que = 0; que < 2; que++) {
        const auto p = que ? yo.datos(queda, t) : yo.estado(queda);
        if (!p) continue;
        if (p->size() > queda) { por_que = "una PDU no cabe en lo concedido"; return false; }
        queda -= p->size();
        if (perdido) continue;
        const auto r = otro.recibir(*p, t);
        if (r.mal) { por_que = "PDU que el otro lado no entiende"; return false; }
        for (const auto &s : r.sdus) llega.push_back(s);
        confirmados += r.confirmados.size();
      }
    }
    if (a.agotado() || b.agotado()) { por_que = "máximo de reenvíos"; return false; }
    if (llega_b.size() == ida.size() && llega_a.size() == vuelta.size() && confirmados == 12 && !a.pendiente() && !b.pendiente()) {
      if (llega_b != ida || llega_a != vuelta) { por_que = "mensajes cambiados"; return false; }
      return true;
    }
  }
  por_que = "no acaba: " + std::to_string(llega_b.size()) + " y " + std::to_string(llega_a.size()) + " mensajes, " + std::to_string(confirmados) + " confirmados";
  return false;
}

}  // namespace

int main(int argc, char **argv) {
  if (argc > 1 && !std::strcmp(argv[1], "curvas")) {
    const int n = argc > 2 ? atoi(argv[2]) : 400;
    const double doppler = argc > 3 ? atof(argv[3]) : -1;
    printf("%% perdido   SNR(dB)");
    for (int s = -10; s <= 8; s++) printf("%6d", s);
    printf("\n");
    const caso *casos[] = {&RAR, &MSG4, &CORTO, &LARGO};
    std::vector<std::future<cuenta>> hilos;
    for (const caso *k : casos)
      for (int s = -10; s <= 8; s++) hilos.push_back(std::async(std::launch::async, probar, *k, s, n, 1, doppler, unsigned(100 + s)));
    for (size_t i = 0; const caso *k : casos) {
      std::vector<cuenta> c;
      for (int s = -10; s <= 8; s++) c.push_back(hilos[i++].get());
      printf("%-13s DCI   ", k->nombre);
      for (const auto &x : c) printf("%6.1f", 100. * x.dci / x.n);
      printf("\n%-13s NPDSCH", k->nombre);
      for (const auto &x : c) printf("%6.1f", 100. * x.bloque / x.n);
      printf("\n");
      fflush(stdout);
    }
    return 0;
  }
  int malas = 0;
  struct { const caso *k; double snr; int n, envios, dci, bloque; const char *que; } pruebas[] = {
    {&RAR, 40, 60, 1, 0, 0, "sin ruido apreciable"}, {&MSG4, 40, 60, 1, 0, 0, "sin ruido apreciable"},
    {&CORTO, 40, 60, 1, 0, 0, "sin ruido apreciable"}, {&LARGO, 40, 40, 1, 0, 0, "sin ruido apreciable"},
    {&RAR, 6, 150, 1, 2, 2, "a 6 dB"}, {&LARGO, -2, 60, 1, 3, 2, "a -2 dB, cuatro repeticiones"},
    {&LARGO, -8, 40, 4, 40, 3, "a -8 dB, hasta cuatro envíos sumados"},
  };
  std::vector<std::future<cuenta>> hilos;
  for (const auto &p : pruebas) hilos.push_back(std::async(std::launch::async, probar, *p.k, p.snr, p.n, p.envios, -1, 7));
  for (size_t i = 0; const auto &p : pruebas) {
    const cuenta q = hilos[i++].get();
    if (q.n != p.n || q.dci > p.dci * p.envios || q.bloque > p.bloque || q.falsas) {
      printf("  FALLA %s %s: de %d, %d DCI y %d bloques perdidos (se admiten %d y %d), %d falsas\n", p.k->nombre, p.que, q.n, q.dci,
             q.bloque, p.dci, p.bloque, q.falsas);
      malas++;
    }
  }
  if (const cuenta q = probar(LARGO, -8, 40, 1, -1, 7); q.bloque < 20) {
    printf("  FALLA: a -8 dB un solo envío no puede llegar tan a menudo (%d de %d)\n", q.n - q.bloque, q.n);
    malas++;
  }
  for (unsigned s = 0; s < 400; s++) {
    std::string por_que;
    // Con los 8 intentos de la configuración y una pérdida del 24 % se agotan en 4 de cada 100 tiradas: es lo que manda la
    // norma, no un fallo. Por eso ahí se pasa sin tope, que solo mira que todo llegue entero
    const bool sin_tope = s % 2;
    if (!rlc(s, s / 2 % 4 * (sin_tope ? .08 : .06), sin_tope ? 100000 : nb::sim::rlc_am::INTENTOS, por_que)) { printf("  FALLA RLC, semilla %u: %s\n", s, por_que.c_str()); if (++malas > 8) break; }
  }
  printf(malas ? "UE con canal: %d pruebas mal\n" : "UE con canal PASS\n", malas);
  return malas != 0;
}
