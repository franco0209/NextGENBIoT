// nextGeNBIot: prueba del receptor NPUSCH con el UE simulado. No necesita el eNB; tarda unos 20 segundos y se ejecuta en
// cada construcción:  g++ -std=c++20 -O3 -march=haswell -ffast-math nb/pruebas/subida.cpp nb/phy/ul/nb_ul.cpp
// No sustituye al banco (tools/banco-subida.sh), que mide curvas y compara con el receptor heredado.
#include <cstdio>
#include <cstdlib>
#include "../phy/ul/nb_ul.h"
#include "../sim/canal.hpp"
#include "../sim/ue_npusch.hpp"

namespace {
nb::sim::generador_canal g(42);
int muestras = 7680;   // 1920: la misma señal, tal como la entregaría la radio a 1,92 MS/s

struct caso { int formato, qm, n_ru, rep, tbs, pci; double snr, cfo; int retardo, envios; bool vecinos = false; };

// Devuelve cuántos de n bloques llegan bien; falsos cuenta los entregados con bits equivocados
int probar(const caso &k, int n, int &falsos) {
  int bien = 0;
  for (int i = 0; i < n; i++) {
    std::vector<uint8_t> tb(size_t(k.formato == 1 ? k.tbs : 1));
    for (auto &b : tb) b = g.azar()() & 1;
    nb_ul_concesion_t c{};
    c.formato = k.formato; c.tono = int(g.azar()() % (k.formato == 1 ? 12 : 4)); c.qm = k.qm; c.n_ru = k.n_ru; c.rep = k.rep;
    c.rnti = 0x101 + int(g.azar()() % 1000); c.pci = k.pci; c.tbs = k.tbs;
    const auto envio = [&](const nb_ul_concesion_t &que, double snr) {
      const int abs = int(g.azar()() % 9000);
      nb::sim::npusch p;
      p.formato = que.formato; p.tono = que.tono; p.qm = k.qm; p.n_ru = k.n_ru; p.rep = k.rep; p.rnti = que.rnti; p.pci = k.pci;
      p.trama = abs / 10; p.subtrama = abs % 10;
      nb::sim::canal ch;
      ch.snr_db = snr; ch.cfo = k.cfo; ch.retardo = k.retardo; ch.ruido = 50;
      auto iq = g.pasar(nb::sim::transmitir(p, tb), ch, size_t(p.subtramas()) * nb::sim::SUBTRAMA);
      if (muestras == 1920) iq = nb::sim::a_1920(iq);
      nb_ul_empezar(&que);
      nb_ul_resultado_t r{};
      for (int s = 0; s < p.subtramas(); s++)
        if (nb_ul_subtrama(&iq[size_t(s) * 2 * size_t(muestras)], (abs + s) / 10, (abs + s) % 10, &r)) break;
      return r;
    };
    nb_ul_resultado_t r{};
    for (int e = 0; e < k.envios && !r.recibido; e++) {
      c.retransmision = e > 0;
      r = envio(c, k.snr);
      if (!k.vecinos) continue;
      auto otro = c;                                 // y entre envío y envío, un bloque que no llega y un ACK de otros módems
      otro.rnti++;
      envio(otro, -15);
      otro.rnti++, otro.formato = 2, otro.tono %= 4;
      envio(otro, 10);
    }
    bool igual = r.recibido;
    if (k.formato == 2) igual = igual && r.ack == tb[0];
    else for (int b = 0; b < k.tbs; b++) igual = igual && ((r.bloque[b / 8] >> (7 - b % 8)) & 1) == tb[size_t(b)];
    bien += igual;
    falsos += r.recibido && !igual;
  }
  return bien;
}
}  // namespace

int main() {
  struct { const char *que; caso k; int n, minimo, maximo; } pruebas[] = {
    {"Msg3 con buena señal", {1, 2, 1, 1, 88, 0, 8, 0, 0, 1}, 60, 60, 60},
    {"Msg3 con 200 Hz de desfase y retardo", {1, 2, 1, 1, 88, 0, 8, 200, 30, 1}, 60, 60, 60},
    {"Msg3 a 5 dB (el heredado pierde todos)", {1, 2, 1, 1, 88, 0, 5, 50, 10, 1}, 60, 58, 60},
    {"datos de 1384 bits en 10 RU", {1, 2, 10, 1, 1384, 0, 7, 50, 10, 1}, 15, 15, 15},
    {"BPSK de 32 bits, celda 301", {1, 1, 1, 1, 32, 301, 4, -80, 5, 1}, 60, 60, 60},
    {"4 repeticiones a -3 dB", {1, 2, 2, 4, 104, 17, -3, 30, 0, 1}, 30, 29, 30},
    {"un solo envío a -3 dB: no puede llegar", {1, 2, 4, 1, 328, 0, -3, 50, 0, 1}, 30, 0, 1},
    {"hasta 4 envíos a -3 dB: combinados, llega", {1, 2, 4, 1, 328, 0, -3, 50, 0, 4}, 30, 29, 30},
    {"ACK y NACK, celda 0", {2, 1, 1, 1, 0, 0, 4, 50, 10, 1}, 200, 200, 200},
    {"ACK y NACK, celda 301", {2, 1, 1, 1, 0, 301, 4, 50, 10, 1}, 200, 200, 200},
    {"solo ruido, datos", {1, 2, 1, 1, 88, 0, -200, 0, 0, 1}, 300, 0, 0},
    {"solo ruido, ACK", {2, 1, 1, 1, 0, 0, -200, 0, 0, 1}, 1500, 0, 8},
    {"lo mismo que arriba con otros módems en medio (O48)", {1, 2, 4, 1, 328, 0, -3, 50, 0, 4, true}, 30, 29, 30},
  };
  int malas = 0;
  for (const int m : {7680, 1920}) for (const auto &p : pruebas) {
    muestras = m;
    if (nb_ul_muestreo(m) != 0) return 1;
    if (&p == pruebas) g = nb::sim::generador_canal(42);   // los mismos bloques a los dos ritmos
    int falsos = 0;
    const int bien = probar(p.k, p.n, falsos);
    const bool ruido = p.k.snr < -100;
    const int valor = ruido ? bien + falsos : bien;
    const bool ok = valor >= p.minimo && valor <= p.maximo && (ruido || falsos == 0);
    if (!ok) { printf("  FALLA a %.2f MS/s %s: %d de %d (se esperaba %d-%d), %d falsos\n", m / 1000., p.que, valor, p.n, p.minimo, p.maximo, falsos); malas++; }
  }
  printf(malas ? "subida: %d pruebas mal\n" : "subida PASS (7,68 y 1,92 MS/s)\n", malas);
  return malas != 0;
}
