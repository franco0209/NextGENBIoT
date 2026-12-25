// nextGeNBIot: radio con un UE simulado dentro (docs/ue-simulado.md). Ocupa el lugar del USRP (liboai_device.so): lo
// que el eNB transmite lo oye el UE (ue_protocolo.hpp) y lo que el UE transmite, con un ruido de ±1 LSB, es lo que el
// eNB recibe. Sin emitir nada. El eNB de una sola tarea escribe la subtrama n+4 antes de leer la n+1, así que el UE
// siempre ha oído la bajada antes de tener que responder.
//
// Variables: NB_CAPTURA_DIR (registro ue.log), NB_UE_MODEMS (varios UE en la misma celda, cada uno con su registro: ue2.log,
// ue3.log...; entran separados NB_UE_SEPARA subtramas y sus NAS tienen largos distintos),
// NB_UE_DESAPARECEN (cuántos de los primeros se apagan al recibir el NAS de bajada), NB_UE_FALLO (mudo, nack, nackdl, sordodl, desfase, rlcmalo, rrcmalo,
// rrcantes), NB_UE_CAUSA, NB_UE_STMSI y NB_UE_GUMMEI (identidad y causa: ver opciones_ue), NB_UE_RLC_MALO
// (con rlcmalo, solo esa PDU), NB_UE_RETARDO (muestras a 7,68),
// NB_UE_AMPLITUD, NB_UE_SEMILLA, NB_UE_PREAMBULO, NB_UE_DESDE (subtrama), NB_UE_NAS (bytes del NAS del Msg5),
// NB_UE_PIERDE (una de cada n subidas de datos no sale), NB_UE_G_CSS (G del espacio de búsqueda común, 16), NB_UE_REPOSO (acceso estando conectado: 1, datos nuevos cuando el eNB deja de dar turnos; 2, en plena bajada),
// NB_UE_SNR_UL, NB_UE_SNR_DL (dB por tono de 15 kHz), NB_UE_CFO (Hz, en la subida) y NB_UE_DOPPLER (Hz): con cualquiera de
// ellas hay canal, el ruido pasa a ser gaussiano de 30 LSB y el módem repite lo que se pierde (canal.hpp, ue_receptor.hpp);
// NB_UE_SEMILLA_CANAL, otro ruido y otro desvanecimiento.
// NB_UE_IMSI=n: módems con NAS de verdad para un núcleo real (tools/nucleo.sh), los IMSI 99970...n, n + 17, n + 34...: así sus
// avisos se reparten por el ciclo, como en una red. Se registran, se duermen cuando la red los suelta y vuelven si les llaman,
// hasta que se acaba el plazo. NB_UE_CP=0: vuelven con SERVICE REQUEST.
// NB_UE_SNR_REGISTRO (dB): la señal hasta que se duermen por primera vez; después, la de NB_UE_SNR_UL y NB_UE_SNR_DL.
// NB_UE_DESPIERTA=archivo: cada vez que aparece (lo borra), los dormidos entran por su cuenta, con la señal del registro.
// NB_UE_PING=n: cada vez que entran por su cuenta mandan un ping de n bytes a la puerta de enlace, dentro del primer mensaje.
// NB_UE_RAI=1: con cada paquete dicen si esperan más (Release assistance indication), y la red los suelta en cuanto acaban.
// NB_UE_CALLA=n: n subtramas después de acabar lo suyo pierden la cobertura y se van a reposo sin despedirse.
// NB_UE_CORTE=n (con canal): en cada acceso, al llegarle los primeros datos se queda n subtramas sin señal, en los dos sentidos.
// NB_UE_PLAZO (subtramas; al pasarlas, se rinde), NB_UE_RITMO_US (microsegundos por subtrama; 0: sin esperar).
#include <cinttypes>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <random>
#include <string>
#include <time.h>
#include <unistd.h>
#include <vector>
#include "ue_protocolo.hpp"
#include "common_lib.h"

namespace {

struct radio {
  struct modem { std::unique_ptr<nb::sim::ue> ue; FILE *log; };
  std::vector<modem> modems;
  int spt = 7680;
  int64_t ts = 0;
  long siguiente = -1;        // próxima subtrama de bajada que se espera
  long plazo = 40000, separa = 320;
  const char *despierta = nullptr;
  uint32_t rng = 12345;
  int64_t ritmo_ns = 1000000;
  timespec proxima{};
  bool arrancada = false;
  std::vector<int16_t> ceros;
  long huecos = 0, desalineadas = 0;
  bool con_canal = false;
  std::mt19937_64 azar{1};
  std::vector<float> ruido;   // gaussiano, de desviación 1
  std::vector<nb::sim::cf> antena;
};

long entero(const char *nombre, long defecto) {
  const char *v = getenv(nombre);
  return v && *v ? strtol(v, nullptr, 10) : defecto;
}

double decimal(const char *nombre, double defecto) {
  const char *v = getenv(nombre);
  return v && *v ? strtod(v, nullptr) : defecto;
}

// Lo que recibe el eNB con canal: la suma de los módems más el ruido del receptor, redondeada una sola vez
void recibir_con_canal(radio *r, int16_t *p, int n) {
  r->antena.assign(size_t(n), {});
  for (auto &m : r->modems) m.ue->subida_con_canal(r->ts, r->antena.data(), n);
  const float s = float(nb::sim::RUIDO_LSB * (r->spt == 1920 ? .5 : 1));
  const size_t tope = r->ruido.size();
  size_t a = r->azar() % tope, b = r->azar() % tope;
  auto entero16 = [](float v) { return int16_t(std::lrint(std::clamp(v, -32768.f, 32767.f))); };
  for (int i = 0; i < n; i++) {
    p[2 * i] = entero16(r->antena[size_t(i)].real() + s * r->ruido[a]);
    p[2 * i + 1] = entero16(r->antena[size_t(i)].imag() + s * r->ruido[b]);
    if (++a == tope) a = 0;
    if (++b == tope) b = 0;
  }
}

// Con AddressSanitizer y detect_leaks=1 deja el informe de fugas; _exit no lo haría. Sin ASan el símbolo no existe.
extern "C" int __lsan_do_recoverable_leak_check() __attribute__((weak));

void acabar(radio *r, const char *motivo) {
  for (auto &m : r->modems) {
    if (!m.log) continue;
    fprintf(m.log, "RESULTADO %s | hitos: %s | huecos %ld, desalineadas %ld\n", motivo, m.ue->resumen().c_str(), r->huecos,
            r->desalineadas);
    fclose(m.log);
    m.log = nullptr;
  }
  fflush(nullptr);   // _exit no vacía los búferes: se perderían las últimas líneas del registro del eNB
  if (__lsan_do_recoverable_leak_check) __lsan_do_recoverable_leak_check();   // con el registro ya cerrado
  _exit(0);
}

int arrancar(openair0_device *) { return 0; }
int nada(openair0_device *) { return 0; }
void terminar(openair0_device *d) {
  auto *r = static_cast<radio *>(d->priv);
  if (r) for (auto &m : r->modems) {
    if (!m.log) continue;
    fprintf(m.log, "RESULTADO interrumpido | hitos: %s\n", m.ue->resumen().c_str());
    fflush(m.log);
  }
}

// Lo que transmite el eNB: la subtrama ts / muestras (contada desde la primera muestra que leyó)
int escribir(openair0_device *d, openair0_timestamp ts, void **buff, int n, int, int) {
  auto *r = static_cast<radio *>(d->priv);
  if (n != r->spt || !buff || !buff[0]) return n;
  if (ts % r->spt) r->desalineadas++;
  const long abs = long((ts + r->spt / 2) / r->spt);
  if (r->siguiente >= 0 && abs < r->siguiente) return n;
  for (long t = r->siguiente; r->siguiente >= 0 && t < abs; t++, r->huecos++)
    for (auto &m : r->modems) m.ue->bajada(t, r->ceros.data());
  for (auto &m : r->modems) m.ue->bajada(abs, static_cast<const int16_t *>(buff[0]));
  r->siguiente = abs + 1;
  return n;
}

int leer(openair0_device *d, openair0_timestamp *pts, void **buff, int n, int cc) {
  auto *r = static_cast<radio *>(d->priv);
  if (r->ritmo_ns) {   // al ritmo del reloj de muestreo, para que las tareas asíncronas (RRC, S1AP) respondan a tiempo
    if (!r->arrancada) {
      clock_gettime(CLOCK_MONOTONIC, &r->proxima);
      r->arrancada = true;
    }
    r->proxima.tv_nsec += r->ritmo_ns * n / r->spt;
    while (r->proxima.tv_nsec >= 1000000000L) r->proxima.tv_nsec -= 1000000000L, r->proxima.tv_sec++;
    clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &r->proxima, nullptr);
  }
  *pts = r->ts;
  for (int a = 0; a < cc; a++) {
    int16_t *p = static_cast<int16_t *>(buff[a]);
    if (!p) continue;
    if (r->con_canal && a == 0) { recibir_con_canal(r, p, n); continue; }
    for (int i = 0; i < 2 * n; i++) {
      r->rng = r->rng * 1664525u + 1013904223u;
      p[i] = int16_t((r->rng >> 28) & 3) - 1;
    }
    if (a == 0) for (auto &m : r->modems) m.ue->subida(r->ts, p, n);
  }
  r->ts += n;
  const long sf = long(r->ts / r->spt);
  if (r->despierta && sf % 200 == 0 && !remove(r->despierta))
    for (size_t i = 0; i < r->modems.size(); i++) r->modems[i].ue->despertar(8 + r->separa * long(i));
  if (std::ranges::all_of(r->modems, [](const auto &m) { return m.ue->terminado(); })) acabar(r, "terminado");
  if (sf > r->plazo) acabar(r, "plazo agotado");
  return n;
}

int frecuencia(openair0_device *, openair0_config_t *, int) { return 0; }
int ganancias(openair0_device *, openair0_config_t *) { return 0; }

}  // namespace

extern "C" int device_init(openair0_device *device, openair0_config_t *cfg) {
  auto *r = new radio;
  const std::string dir = getenv("NB_CAPTURA_DIR") ? getenv("NB_CAPTURA_DIR") : ".";
  const int n_rb = cfg[0].sample_rate < 3e6 ? 6 : 25;
  nb::sim::opciones_ue o;
  o.n_rb = n_rb;
  o.prb = n_rb == 6 ? 5 : 22;
  o.fallo = getenv("NB_UE_FALLO") ? getenv("NB_UE_FALLO") : "";
  o.retardo = int(entero("NB_UE_RETARDO", 0));
  o.amplitud = double(entero("NB_UE_AMPLITUD", 300));
  o.semilla = uint32_t(entero("NB_UE_SEMILLA", 0));
  o.largo_nas = int(entero("NB_UE_NAS", 0));
  o.espera_release = entero("NB_UE_LIBERACION", 0) != 0;
  o.veces = int(entero("NB_UE_VECES", 1));
  o.reposo = int(entero("NB_UE_REPOSO", 0));
  o.ndi_rar0 = entero("NB_UE_NDI_RAR", 0) != 0;
  o.rlc_malo = int(entero("NB_UE_RLC_MALO", 0));
  o.causa = int(entero("NB_UE_CAUSA", -1));
  o.stmsi = int(entero("NB_UE_STMSI", 0));
  o.esm = entero("NB_UE_ESM", 0) != 0;
  o.gummei = int(entero("NB_UE_GUMMEI", 0));
  o.pierde = int(entero("NB_UE_PIERDE", 0));
  o.g_css = int(entero("NB_UE_G_CSS", 16));
  o.preambulo = int(entero("NB_UE_PREAMBULO", 3));
  o.desde = entero("NB_UE_DESDE", 2000);
  for (const char *v : {"NB_UE_SNR_UL", "NB_UE_SNR_DL", "NB_UE_CFO", "NB_UE_DOPPLER"})
    if (const char *x = getenv(v); x && *x) r->con_canal = true;
  const long abonado = entero("NB_UE_IMSI", 0);
  if (abonado) {
    r->con_canal = true;
    o.cp = entero("NB_UE_CP", 1) != 0;
    o.calla = int(entero("NB_UE_CALLA", 0));
    o.ping = int(entero("NB_UE_PING", 0));
    o.rai = entero("NB_UE_RAI", 0) != 0;
    if (const char *v = getenv("NB_UE_SNR_REGISTRO"); v && *v) o.snr_registro = strtod(v, nullptr);
    // Las de docker/nucleo/abonados.js
    o.k = {0x46, 0x5b, 0x5c, 0xe8, 0xb1, 0x99, 0xb4, 0x9f, 0xaa, 0x5f, 0x0a, 0x2e, 0xe2, 0x38, 0xa6, 0xbc};
    o.opc = {0xe8, 0xed, 0x28, 0x9d, 0xeb, 0xa9, 0x52, 0xe4, 0x28, 0x3b, 0x54, 0xe8, 0x8e, 0x61, 0x83, 0xca};
  }
  o.canal.activo = r->con_canal;
  o.corte = int(entero("NB_UE_CORTE", 0));
  o.canal.snr_ul = decimal("NB_UE_SNR_UL", o.canal.snr_ul);
  o.canal.snr_dl = decimal("NB_UE_SNR_DL", o.canal.snr_dl);
  o.canal.cfo = decimal("NB_UE_CFO", o.canal.cfo);
  o.canal.doppler = decimal("NB_UE_DOPPLER", o.canal.doppler);
  o.canal.semilla = uint64_t(entero("NB_UE_SEMILLA_CANAL", 1)) * 1000;
  if (r->con_canal) {
    r->azar.seed(o.canal.semilla + 999);
    std::normal_distribution<float> normal;
    r->ruido.resize(1 << 20);
    for (auto &v : r->ruido) v = normal(r->azar);
  }
  r->spt = n_rb == 6 ? 1920 : 7680;
  r->plazo = entero("NB_UE_PLAZO", 40000);
  r->separa = entero("NB_UE_SEPARA", 320);
  r->despierta = getenv("NB_UE_DESPIERTA");
  r->ritmo_ns = entero("NB_UE_RITMO_US", 1000) * 1000;
  r->ceros.assign(size_t(2 * r->spt), 0);
  const int modems = int(entero("NB_UE_MODEMS", 1)), largo = o.largo_nas;
  for (int i = 0; i < modems; i++) {
    FILE *log = fopen((dir + "/ue" + (i ? std::to_string(i + 1) : "") + ".log").c_str(), "w");
    if (!log) return -1;
    o.desaparece = i < entero("NB_UE_DESAPARECEN", 0);
    if (abonado) {
      char imsi[24];
      snprintf(imsi, sizeof imsi, "99970%010ld", abonado + 17 * i);
      o.imsi = imsi;
    }
    if (i) {
      o.desde += r->separa;
      o.preambulo = (o.preambulo + 5) % 12;
      o.semilla += 0x01000193;
      o.canal.semilla++;
      o.largo_nas = std::max(largo, 20) + i;
    }
    fprintf(log, "UE simulado: %d PRB, %.2f MS/s, fallo '%s', retardo %d, amplitud %.0f\n", n_rb, cfg[0].sample_rate / 1e6,
            o.fallo.c_str(), o.retardo, o.amplitud);
    if (r->con_canal)
      fprintf(log, "canal: SNR de subida %.1f dB, de bajada %.1f dB, CFO %.0f Hz, Doppler %.1f Hz, semilla %llu\n", o.canal.snr_ul,
              o.canal.snr_dl, o.canal.cfo, o.canal.doppler, static_cast<unsigned long long>(o.canal.semilla));
    r->modems.push_back({std::make_unique<nb::sim::ue>(o, log), log});
  }
  fprintf(stderr, "[UE] radio con UE simulado: %.2f MS/s\n", cfg[0].sample_rate / 1e6);
  device->priv = r;
  device->type = USRP_B200_DEV;
  device->openair0_cfg = cfg;
  device->trx_start_func = arrancar;
  device->trx_stop_func = nada;
  device->trx_end_func = terminar;
  device->trx_write_func = escribir;
  device->trx_read_func = leer;
  device->trx_get_stats_func = nada;
  device->trx_reset_stats_func = nada;
  device->trx_set_freq_func = frecuencia;
  device->trx_set_gains_func = ganancias;
  return 0;
}
