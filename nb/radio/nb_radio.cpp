// nextGeNBIot, núcleo propio: el bucle de la capa de radio (nb_radio.h).
#include "nb_radio.h"
#include <cinttypes>
#include <cstdarg>
#include <cstdio>
#include "escucha.hpp"
#include "nprach.h"
#include "ofdm.hpp"
#include "ordenes.hpp"

namespace {

constexpr std::uint32_t VUELTA = 1024 * 10240;   // subtramas en las 1024 hipertramas
constexpr int MAX_MUESTRAS = 7680, AMPLITUD = 512;

nb_radio_config_t cfg;
nb_radio_entorno_t ent;
nb::radio::Ofdm ofdm;
nb::radio::Ordenes ordenes;
nb::radio::Escucha escucha;
nb_nprach_t nprach{320, 8, 0, 12};
int muestras;                                    // por subtrama

alignas(32) std::int32_t rx[10 * MAX_MUESTRAS], tx[10 * MAX_MUESTRAS], rejilla[14 * 512];

__attribute__((format(printf, 2, 3))) void decir(int nivel, const char *formato, ...) {
  char linea[256];
  va_list a;
  va_start(a, formato);
  std::vsnprintf(linea, sizeof linea, formato, a);
  va_end(a);
  ent.registro(nivel, linea);
}
template <class... A>
void informar(const char *formato, A... a) {
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wformat-security"
#pragma GCC diagnostic ignored "-Wformat-nonliteral"
  decir(NB_RADIO_INFO, formato, a...);
#pragma GCC diagnostic pop
}

void preambulos(int t, nb_radio_recibido_t &r) {
  double razon[NPRACH_MAX];
  int comienzo;
  r.n_preambulos = nb_nprach_detectar(&nprach, reinterpret_cast<const std::int16_t *>(rx), muestras, t, &comienzo, r.preambulo, razon);
  if (!r.n_preambulos) return;
  r.trama_preambulo = comienzo / 10;
  decir(NB_RADIO_SALIDA, "\ndetection !!!   at frame %i ", r.trama_preambulo);
  for (int i = 0; i < r.n_preambulos; i++)
    decir(NB_RADIO_SALIDA, "estimated subaccier = %i (metric/median = %.0f)", r.preambulo[i], razon[i]);
}

// Con las muestras de la subtrama t ya en rx: deja en tx la t+4
bool procesar(std::uint32_t t, int escala, int &trama_preambulo) {
  nb_radio_recibido_t r{};
  r.trama_preambulo = trama_preambulo;
  preambulos(int(t % 10240), r);
  trama_preambulo = r.trama_preambulo;
  escucha.subtrama(reinterpret_cast<const std::int16_t *>(rx), int(t % 10240), nprach, r, decir);

  const nb_mac_orden_t *o = ent.turno(t, &r);
  ordenes.aplicar(o->bajada, [](const char *f, auto... a) { informar(f, a...); });
  for (int i = 0; i < o->n_subidas; i++) escucha.conceder(o->subida[i]);

  const std::uint32_t sale = (t + 4) % VUELTA;
  std::memset(rejilla, 0, std::size_t(14 * ofdm.fft) * sizeof *rejilla);
  if (nb_dl_subtrama(int(sale / 10 % 1024), int(sale % 10), ordenes.mib, rejilla) < 0) return false;
  ofdm.modular(rejilla, tx + sale % 10 * std::uint32_t(muestras), escala);
  return true;
}

}  // namespace

int nb_radio_configurar(const nb_radio_config_t *c, const nb_radio_entorno_t *e) {
  cfg = *c;
  ent = *e;
  if (c->n_rb != 25 && c->n_rb != 6) return -1;
  if (c->adelanto != 3 && c->adelanto != 4) return -1;
  if (!c->nuevo && !c->heredado) return -1;
  if (c->n_rb == 6 && c->heredado) return -1;
  const int q = c->n_rb == 25 ? 4 : 1;
  ofdm = {128 * q, 10 * q, 9 * q, e->idft};
  muestras = ofdm.subtrama();
  escucha.configurar(cfg, muestras);

  nb_dl_celda_t d{};
  d.pci = c->pci;
  d.modo = c->modo;
  d.amp = AMPLITUD;
  d.n_rb = c->n_rb;
  d.prb = c->n_rb == 6 ? 5 : 22;                      // el del ancla
  d.fft = ofdm.fft;
  d.cp0 = ofdm.cp0;
  d.cp = ofdm.cp;
  d.escala = c->tx_escala - (c->n_rb == 6);           // la IFFT de 128 da el doble de amplitud
  d.rel13_5 = c->rel13_5;
  d.crs_lte = c->modo >= 2 ? 0 : c->crs_lte;          // solo tiene sentido in-band
  if (nb_dl_configurar(&d) != 0) return -1;
  decir(NB_RADIO_INFO, "NB-IoT runtime options: rel13_5=%d lte_crs=%d opmode=%d tx_shift=%d", d.rel13_5, d.crs_lte, d.modo, d.escala);
  for (auto &x : tx) x = 0x00010001;                  // casi silencio hasta la primera subtrama propia
  return 0;
}

void nb_radio_acceso(int periodo, int inicio, int sc_inicial, int num_sc, int rmax, int sib1) {
  nprach = {periodo, inicio, sc_inicial, num_sc};
  ordenes.rmax_acceso = rmax;
  ordenes.info_sib1 = sib1;
}

int nb_radio_tono_libre(void) { return nb_nprach_tono_libre(&nprach); }

const char *nb_radio_correr(const nb_radio_equipo_t *q, volatile int *salir) {
  std::uint32_t t = std::uint32_t(cfg.hsfn_inicial) % 1024 * 10240;
  std::int64_t marca = 0;                             // la de la radio al empezar la última subtrama leída
  int trama_preambulo = -1;
  const int n = muestras;

  decir(NB_RADIO_INFO, "RF TX lead %d subframes", cfg.adelanto);
  for (bool primera = true;; primera = false, t = (t + 1) % VUELTA) {
    std::int64_t m = 0;
    const int leidas = q->leer(q->quien, &m, rx + int(t % 10) * n, n);
    if (leidas != n) {
      decir(NB_RADIO_ERROR, "rx_rf: Asked for %d samples, got %d from USRP", n, leidas);
      return "problem receiving samples";
    }
    // Un hueco en las muestras no cambia la cuenta de subtramas: se sigue desde la nueva marca
    if (!primera && m - marca != n) decir(NB_RADIO_INFO, "rx_rf: rfdevice timing drift of %" PRId64 " samples", m - marca - n);
    marca = m;
    if (*salir) return nullptr;

    if (!procesar(t, q->escala, trama_preambulo)) return "la bajada no esta configurada";
    if (*salir) return nullptr;

    const int emitidas = q->emitir(q->quien, marca + std::int64_t(cfg.adelanto) * n - q->avance,
                                   tx + int((t + std::uint32_t(cfg.adelanto)) % 10) * n, n);
    if (emitidas != n) {
      decir(NB_RADIO_ERROR, "TX : Timeout (sent %d/%d)", emitidas, n);
      return "problem transmitting samples";
    }
  }
}
