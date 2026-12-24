// nextGeNBIot: banco de subida. Ocupa el lugar de la radio (liboai_device.so): cuando el eNB la abre, ya ha inicializado
// la capa física, y el banco la usa para pasar por los receptores la señal del UE simulado. Escribe los resultados y
// termina el proceso. No emite ni recibe nada.
//
// Entrada, $NB_CAPTURA_DIR/banco.txt, un escenario por línea:
//   nombre formato msg3 mcs i_ru i_rep cfo_hz retardo doppler_hz ruido_lsb snr_min snr_max paso bloques max_tx [p_callado]
//   p_callado: probabilidad de que el UE no oiga la concesión y no transmita (por defecto 0)
// Salida, $NB_CAPTURA_DIR/banco.csv: escenario,receptor (heredado, nuevo o nuevo-1920),snr_db,bloques,fallos,falsos,tx_medias,us_por_subtrama,us_peor
//   us_peor = percentil 99 de la subtrama más lenta de cada transmisión (la que decodifica).
// Con snr_min <= -90 no se transmite nada: «falsos» cuenta las falsas alarmas.
//   fallos = bloques sin recibir (o ACK/NACK equivocado) tras max_tx transmisiones; falsos = CRC bueno y bits malos.
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <memory>
#include <sstream>
#include <unistd.h>
#include "canal.hpp"
#include "../phy/ul/receptor.hpp"
#include "ue_npusch.hpp"
#ifdef NB_RECEPTOR_NUEVO
#include "../phy/ul/npusch.hpp"
#endif
#include "common_lib.h"

extern "C" {
int heredado_listo(void);
void heredado_empezar(int, int, int, int, int, int, int, int, int);
void heredado_subtrama(const int16_t *, int, int);
int heredado_resultado(int, uint8_t *, int);
}

namespace {

// TS 36.213, tabla 16.5.1.2-2
constexpr int UL_TBS_Table[11][8] = {
    {16, 32, 56, 88, 120, 152, 208, 256},      {24, 56, 88, 144, 176, 208, 256, 344},     {32, 72, 144, 176, 208, 256, 328, 424},
    {40, 104, 176, 208, 256, 328, 440, 568},   {56, 120, 208, 256, 328, 408, 552, 680},   {72, 144, 224, 328, 424, 504, 680, 872},
    {88, 176, 256, 392, 504, 600, 808, 1000},  {104, 224, 328, 472, 584, 712, 1000, 1224}, {120, 256, 392, 536, 680, 808, 1096, 1384},
    {136, 296, 456, 616, 776, 936, 1256, 1544}, {144, 328, 504, 680, 872, 1000, 1384, 1736}};

struct heredado : nb::receptor_npusch {
  nb::concesion c;
  std::string nombre() const override { return "heredado"; }
  void empezar(const nb::concesion &n) override {
    c = n;
    heredado_empezar(c.formato, c.msg3, c.mcs, c.i_ru, c.i_rep, c.tono, c.rv, c.rnti, c.tbs / 8);
  }
  void subtrama(const int16_t *iq, int trama, int sf) override { heredado_subtrama(iq, trama, sf); }
  bool resultado(std::vector<uint8_t> &bits) override {
    std::vector<uint8_t> b(400);
    const int r = heredado_resultado(c.formato, b.data(), c.tbs / 8);
    if (c.formato == 2) { bits = {uint8_t(r == 1)}; return r != 0; }   // siempre decide: ACK o NACK
    bits.clear();
    for (int i = 0; i < c.tbs; i++) bits.push_back((b[i / 8] >> (7 - i % 8)) & 1);
    return r == 1;
  }
};

struct escenario {
  std::string nombre;
  int formato, msg3, mcs, i_ru, i_rep;
  nb::sim::canal canal;
  double snr0, snr1, paso;
  int bloques, max_tx;
  double callado = 0;
};

void ejecutar(const escenario &e, std::vector<std::unique_ptr<nb::receptor_npusch>> &rx, FILE *sal) {
  static const int I_TBS[11] = {0, 2, 1, 3, 4, 5, 6, 7, 8, 9, 10}, N_RU[8] = {1, 2, 3, 4, 5, 6, 8, 10};
  nb::sim::generador_canal g(20261220);
  nb::concesion c;
  c.formato = e.formato; c.msg3 = e.msg3; c.mcs = e.mcs; c.i_ru = e.i_ru; c.i_rep = e.i_rep; c.rep = 1 << e.i_rep;
  if (e.formato == 1) {
    c.n_ru = e.msg3 ? (e.mcs == 0 ? 4 : e.mcs == 1 ? 3 : 1) : N_RU[e.i_ru];
    c.qm = e.msg3 ? (e.mcs == 0 ? 1 : 2) : (e.mcs < 2 ? 1 : 2);
    c.tbs = e.msg3 ? 88 : UL_TBS_Table[I_TBS[e.mcs]][e.i_ru];
  } else { c.qm = 1; c.n_ru = 1; c.tbs = 128; }

  struct cuenta { int fallos = 0, falsos = 0; long tx = 0, sf = 0; double us = 0; std::vector<double> peor; };
  for (double snr = e.snr0; snr <= e.snr1 + 1e-9; snr += e.paso) {
    std::vector<cuenta> n(rx.size());
    for (int b = 0; b < e.bloques; b++) {
      std::vector<uint8_t> tb(e.formato == 1 ? c.tbs : 1);
      for (auto &x : tb) x = g.azar()() & 1;
      c.tono = e.formato == 1 ? int(g.azar()() % 12) : int(g.azar()() % 4);
      std::vector<bool> hecho(rx.size(), false);
      for (int t = 0; t < e.max_tx; t++) {
        bool falta = false;
        for (bool h : hecho) falta |= !h;
        if (!falta) break;
        const int abs = int(g.azar()() % 9000);
        c.trama = abs / 10; c.subtrama = abs % 10; c.nuevo = t == 0;
        nb::sim::npusch p;
        p.formato = c.formato; p.tono = c.tono; p.qm = c.qm; p.n_ru = c.n_ru; p.rep = c.rep; p.rv = c.rv; p.rnti = c.rnti;
        p.trama = c.trama; p.subtrama = c.subtrama;
        auto canal = e.canal;
        canal.snr_db = e.callado > 0 && g.uniforme(0, 1) < e.callado ? -200 : snr;
        const auto iq = g.pasar(nb::sim::transmitir(p, tb), canal, size_t(c.subtramas()) * nb::sim::SUBTRAMA);
        std::vector<int16_t> iq1920;
        for (size_t r = 0; r < rx.size(); r++) {
          if (hecho[r]) continue;
          const size_t muestras = size_t(rx[r]->muestras());
          if (muestras == 1920 && iq1920.empty()) iq1920 = nb::sim::a_1920(iq);
          const auto &x = muestras == 1920 ? iq1920 : iq;
          rx[r]->empezar(c);
          double peor = 0;
          for (int s = 0; s < c.subtramas(); s++) {
            const auto t0 = std::chrono::steady_clock::now();
            rx[r]->subtrama(&x[size_t(s) * 2 * muestras], ((abs + s) / 10) % 1024, (abs + s) % 10);
            const double us = std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - t0).count();
            n[r].us += us;
            peor = std::max(peor, us);
          }
          n[r].peor.push_back(peor);
          std::vector<uint8_t> bits;
          const bool ok = rx[r]->resultado(bits);
          n[r].sf += c.subtramas();
          n[r].tx++;
          if (ok && bits == tb && snr > -90) hecho[r] = true;
          else if (ok) n[r].falsos++;
        }
      }
      for (size_t r = 0; r < rx.size(); r++) n[r].fallos += !hecho[r];
    }
    for (auto &x : n) std::sort(x.peor.begin(), x.peor.end());
    for (size_t r = 0; r < rx.size(); r++)
      fprintf(sal, "%s,%s,%.2f,%d,%d,%d,%.3f,%.1f,%.0f\n", e.nombre.c_str(), rx[r]->nombre().c_str(), snr, e.bloques, n[r].fallos,
              n[r].falsos, double(n[r].tx) / e.bloques, n[r].us / double(n[r].sf), n[r].peor[n[r].peor.size() * 99 / 100]);
    fflush(sal);
  }
}

}  // namespace

extern "C" int device_init(openair0_device *, openair0_config_t *) {
  const std::string dir = getenv("NB_CAPTURA_DIR") ? getenv("NB_CAPTURA_DIR") : ".";
  std::ifstream f(dir + "/banco.txt");
  FILE *sal = fopen((dir + "/banco.csv").c_str(), "w");
  if (!f || !sal || !heredado_listo()) {
    fprintf(stderr, "[BANCO] no puede empezar (banco.txt %d, banco.csv %d, receptor %d)\n", bool(f), sal != nullptr, heredado_listo());
    _exit(1);
  }
  if (!getenv("NB_BANCO_VERBOSO") && !freopen("/dev/null", "w", stdout)) _exit(1);   // el receptor heredado escribe mucho
  std::vector<std::unique_ptr<nb::receptor_npusch>> rx;
  rx.push_back(std::make_unique<heredado>());
#ifdef NB_RECEPTOR_NUEVO
  rx.push_back(std::make_unique<nb::phy::receptor_npusch_nb>());
  rx.push_back(std::make_unique<nb::phy::receptor_npusch_nb>(1920));   // la misma señal, diezmada como en la radio
#endif
  for (std::string l; std::getline(f, l);) {
    if (l.empty() || l[0] == '#') continue;
    std::istringstream s(l);
    escenario e;
    if (!(s >> e.nombre >> e.formato >> e.msg3 >> e.mcs >> e.i_ru >> e.i_rep >> e.canal.cfo >> e.canal.retardo >> e.canal.doppler
            >> e.canal.ruido >> e.snr0 >> e.snr1 >> e.paso >> e.bloques >> e.max_tx)) {
      fprintf(stderr, "[BANCO] línea mal formada: %s\n", l.c_str());
      _exit(1);
    }
    s >> e.callado;
    ejecutar(e, rx, sal);
  }
  fclose(sal);
  fprintf(stderr, "[BANCO] terminado\n");
  _exit(0);
}
