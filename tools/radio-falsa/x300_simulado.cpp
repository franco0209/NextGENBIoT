/* nextGeNBIot: X300 simulado a nivel de UHD, para probar el CONTROLADOR REAL (usrp_lib.cpp) y la libuhd real sin
 * hardware. Se carga con LD_PRELOAD y sustituye solo uhd::device::find y uhd::usrp::multi_usrp::make.
 *
 *  - Recepción: el mismo ruido que captura.c (misma semilla), en paquetes como los del X300 y con marca de tiempo,
 *    desde el instante que pide el controlador.
 *  - Transmisión: comprueba las marcas de tiempo y guarda la huella de cada bloque en huellas.txt con el mismo formato y
 *    el mismo origen de tiempos que captura.c, así que se compara con el oráculo DL. El controlador entrega las
 *    muestras multiplicadas por 16 (iq_txshift = 4): aquí se deshace. Si alguna se hubiera desbordado, la huella no
 *    coincidiría.
 *  - X300_DESBORDES="12,20.5": a esos segundos de señal, RX OVERFLOW como en UHD 4.10 (x300_radio_control.cpp y
 *    rfnoc_rx_streamer.cpp): se entregan las muestras anteriores, recv devuelve el aviso, y la recepción vuelve sola
 *    50 ms después, en un instante que no tiene por qué caer en la rejilla de muestras.
 *  - radio.txt: frecuencias, ganancias, tasas y anchos de banda que pidió el controlador.
 *
 * No prueba la FPGA, la red, el oscilador ni los tiempos de un X300 de verdad. */
#include "usrp_base.hpp"
#include <uhd/device.hpp>
#include <uhd/types/ranges.hpp>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cinttypes>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <memory>
#include <string>
#include <thread>
#include <chrono>
#include <vector>
#include <time.h>
#include <sys/resource.h>

namespace {

// PERFIL=1: intervalos entre envíos del mismo hilo, en microsegundos.
struct perfil_tx {
  bool activo = getenv("NB_CAPTURA_PERFIL") && !strcmp(getenv("NB_CAPTURA_PERFIL"), "1");
  double anterior = 0, dormido = 0, pedido = 0;
  double rx = 0, tx = 0;
  int64_t cpu = 0;
  rusage uso{};
  void medir(double ahora, double retraso, int64_t muestra) {
    timespec t{};
    clock_gettime(CLOCK_THREAD_CPUTIME_ID, &t);
    const int64_t total = int64_t(t.tv_sec) * 1000000 + t.tv_nsec / 1000;
    rusage u{};
    getrusage(RUSAGE_THREAD, &u);
    if (anterior && (ahora - anterior > .002 || retraso > 0))
      fprintf(stderr, "[PERFIL] mono=%.6f muestra=%" PRId64 " intervalo=%.0f cpu=%" PRId64
              " nanosleep=%.0f pedido=%.0f voluntarios=%ld involuntarios=%ld retraso=%.0f rx=%.0f tx=%.0f\n",
              ahora, muestra, (ahora-anterior)*1e6, total-cpu, dormido*1e6, pedido*1e6,
              u.ru_nvcsw-uso.ru_nvcsw, u.ru_nivcsw-uso.ru_nivcsw, retraso*1e6, rx*1e6, tx*1e6);
    anterior = ahora;
    cpu = total;
    uso = u;
    dormido = pedido = 0;
    rx = tx = 0;
  }
};
thread_local perfil_tx perfil;


constexpr int PAQUETE = 364;        /* sc16 en una trama de 1500 bytes */

int64_t env(const char *n, int64_t d) { const char *v = getenv(n); return v && *v ? strtoll(v, nullptr, 10) : d; }

uint64_t fnv1a64(const void *datos, size_t n) {
  const uint8_t *p = static_cast<const uint8_t *>(datos);
  uint64_t h = 0xcbf29ce484222325ULL;
  for (size_t i = 0; i < n; i++) { h ^= p[i]; h *= 0x100000001b3ULL; }
  return h;
}

struct estado {
  double tasa = 0;
  double origen = 0;                /* reloj del equipo: segundos en get_time_now() cuando el real valía t0 */
  timespec t0{};
  std::atomic<int64_t> primera{-1}; /* marca de la primera muestra recibida */
  std::atomic<long> fallos{0}, bloques{0}, sin_escalar{0};
  FILE *huellas = nullptr, *radio = nullptr;
  bool ritmo = true;
  double ahora() const {
    timespec t; clock_gettime(CLOCK_MONOTONIC, &t);
    return origen + (t.tv_sec - t0.tv_sec) + (t.tv_nsec - t0.tv_nsec) / 1e9;
  }
  void fallo(const char *que, int64_t a, int64_t b) {
    if (fallos++ < 20) fprintf(stderr, "[X300 SIM] FALLO: %s (%" PRId64 ", %" PRId64 ")\n", que, a, b);
  }
  void anotar(const char *que, double v, size_t canal) { if (radio) { fprintf(radio, "%s[%zu] = %.6f\n", que, canal, v); fflush(radio); } }
};
estado E;

// Un único productor (send) y un consumidor. Con reloj real, ni fprintf ni
// fflush deben bloquear al hilo de radio cuando el disco tarda en responder.
struct huella_tx {
  int64_t muestra;
  size_t n;
  uint64_t hash;
  void escribir() const {
    fprintf(E.huellas, "%" PRId64 " %zu %016" PRIx64 "\n", muestra, n, hash);
  }
};
struct cola_huellas {
  static constexpr size_t capacidad = 8192;
  huella_tx datos[capacidad]{};
  std::atomic<size_t> entrada{0}, salida{0};
  std::atomic<bool> fin{false};
  std::thread escritor;
  void guardar(huella_tx h) {
    const size_t i = entrada.load(std::memory_order_relaxed);
    if (i - salida.load(std::memory_order_acquire) >= capacidad) {
      E.fallo("cola de huellas llena", h.muestra, capacidad);
      return;
    }
    datos[i % capacidad] = h;
    entrada.store(i + 1, std::memory_order_release);
  }
  void escribir() {
    size_t i = 0;
    for (;;) {
      const bool terminar = fin.load();
      const size_t limite = entrada.load(std::memory_order_acquire);
      while (i != limite) {
        datos[i % capacidad].escribir();
        if ((++i & 1023) == 0) fflush(E.huellas);
      }
      salida.store(i, std::memory_order_release);
      if (terminar) return;
      std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
  }
} cola;

struct tramo_simulado {
  double &acumulado;
  double inicio;
  ~tramo_simulado() { if (perfil.activo) acumulado += E.ahora() - inicio; }
};

struct rx_sim : uhd::rx_streamer {
  int64_t siguiente = -1;
  std::vector<int64_t> cortes;       // marcas en las que se desborda
  bool aviso_guardado = false;
  uint32_t rng = 12345;
  size_t spp;
  explicit rx_sim(size_t s) : spp(s) {}
  size_t get_num_channels() const override { return 1; }
  size_t get_max_num_samps() const override { return spp; }
  size_t recv(const buffs_type &b, size_t n, uhd::rx_metadata_t &md, double timeout, bool) override {
    tramo_simulado tramo{perfil.rx, perfil.activo ? E.ahora() : 0};
    md.reset();
    if (aviso_guardado) { aviso_guardado = false; md.error_code = uhd::rx_metadata_t::ERROR_CODE_TIMEOUT; return 0; }
    if (siguiente < 0) { md.error_code = uhd::rx_metadata_t::ERROR_CODE_TIMEOUT; return 0; }
    /* como UHD: no vuelve hasta completar lo pedido; el plazo se aplica a cada paquete y la marca es la del primero */
    int16_t *p = static_cast<int16_t *>(b[0]);
    const int64_t inicio = siguiente;
    size_t hechas = 0;
    while (hechas < n) {
      if (!cortes.empty() && siguiente >= cortes.front()) {
        if (hechas) break;          /* primero, lo que ya estaba en los búferes; el aviso, en la llamada siguiente */
        cortes.erase(cortes.begin());
        const double t = E.ritmo ? E.ahora() : siguiente / E.tasa;
        siguiente = int64_t(std::ceil((t + 0.05) * E.tasa)) + 1234;
        md.error_code = uhd::rx_metadata_t::ERROR_CODE_OVERFLOW;
        fprintf(stderr, "[X300 SIM] RX OVERFLOW: vuelve en la muestra %" PRId64 "\n", siguiente);
        return 0;
      }
      size_t k = std::min(n - hechas, spp);
      if (!cortes.empty()) k = std::min<size_t>(k, size_t(cortes.front() - siguiente));
      if (E.ritmo) {                /* las muestras existen cuando el reloj del equipo las alcanza */
        const double espera = (siguiente + int64_t(k)) / E.tasa - E.ahora();
        if (espera > timeout) {      /* como UHD: si ya hay algo, se entrega y el TIMEOUT queda para la llamada siguiente */
          if (!hechas) md.error_code = uhd::rx_metadata_t::ERROR_CODE_TIMEOUT; else aviso_guardado = true;
          break;
        }
        if (espera > 0) {
          timespec t{time_t(espera), long((espera - time_t(espera)) * 1e9)};
          const double inicio_espera = perfil.activo ? E.ahora() : 0;
          nanosleep(&t, nullptr);
          if (perfil.activo) {
            perfil.dormido += E.ahora() - inicio_espera;
            perfil.pedido += espera;
          }
        }
      }
      for (size_t i = 0; i < 2 * k; i++) { rng = rng * 1664525u + 1013904223u; *p++ = int16_t((rng >> 28) & 3) - 1; }
      siguiente += k;
      hechas += k;
    }
    if (!hechas) return 0;
    int64_t esperado = -1;
    E.primera.compare_exchange_strong(esperado, inicio);
    md.has_time_spec = true;
    md.time_spec = uhd::time_spec_t::from_ticks(inicio, E.tasa);
    return hechas;
  }
  void issue_stream_cmd(const uhd::stream_cmd_t &c) override {
    if (c.stream_mode == uhd::stream_cmd_t::STREAM_MODE_START_CONTINUOUS) {
      if (c.stream_now) E.fallo("el arranque debe tener hora", 0, 0);
      siguiente = c.time_spec.to_ticks(E.tasa);
      if (const char *v = getenv("X300_DESBORDES"))
        for (const char *q = v; *q;) { char *f; const double s = strtod(q, &f); if (f == q) break; cortes.push_back(siguiente + int64_t(s * E.tasa) + 321); q = *f ? f + 1 : f; }
      if (c.time_spec.get_real_secs() < E.ahora()) E.fallo("orden de arranque tardía", siguiente, 0);
    } else if (c.stream_mode == uhd::stream_cmd_t::STREAM_MODE_NUM_SAMPS_AND_DONE) siguiente = int64_t(E.ahora() * E.tasa);   /* el barrido */
    else siguiente = -1;
  }
  void post_input_action(const std::shared_ptr<uhd::rfnoc::action_info> &, const size_t) override {}
};

struct tx_sim : uhd::tx_streamer {
  int64_t esperada = -1;
  size_t get_num_channels() const override { return 1; }
  size_t get_max_num_samps() const override { return PAQUETE; }
  size_t send(const buffs_type &b, const size_t n, const uhd::tx_metadata_t &md, const double) override {
    static int16_t original[2 * 30720];
    if (n == 0) { if (!md.end_of_burst) E.fallo("envío vacío sin fin de ráfaga", 0, 0); return 0; }
    if (!md.has_time_spec) { E.fallo("bloque sin marca de tiempo", int64_t(n), 0); return n; }
    const int64_t t = md.time_spec.to_ticks(E.tasa);
    if (esperada >= 0 && t != esperada) E.fallo("hueco o solape entre bloques transmitidos", t, esperada);
    esperada = t + n;
    if (E.ritmo) {
      const double ahora = E.ahora();
      const double retraso = ahora - md.time_spec.get_real_secs();
      if (perfil.activo) perfil.medir(ahora, retraso, t);
      if (retraso > 0)
        E.fallo("transmisión tardía (muestra, retraso en us)", t, int64_t(retraso * 1e6 + 0.5));
    }
    tramo_simulado tramo{perfil.tx, perfil.activo ? E.ahora() : 0};
    const int16_t *p = static_cast<const int16_t *>(b[0]);
    for (size_t i = 0; i < 2 * n; i++) { original[i] = int16_t(p[i] >> 4); if (p[i] & 15) E.sin_escalar++; }
    if (E.huellas) {
      const huella_tx h{t - E.primera.load() + (E.tasa == 1920000 ? 13 : 50), n, fnv1a64(original, 4 * n)};
      const long numero = ++E.bloques;
      if (E.ritmo) cola.guardar(h);
      else {
        h.escribir();
        if ((numero & 1023) == 0) fflush(E.huellas);
      }
    }
    return n;
  }
  bool recv_async_msg(uhd::async_metadata_t &, double) override { return false; }
  void post_output_action(const std::shared_ptr<uhd::rfnoc::action_info> &, const size_t) override {}
};

struct x300_sim : usrp_base {
  std::map<std::string, double> v;
  double pon(const char *q, double x, size_t c) { if (c == ALL_CHANS) c = 0; E.anotar(q, x, c); return v[std::string(q) + char('0' + c)] = x; }
  double da(const char *q, size_t c) { return v[std::string(q) + char('0' + c)]; }
  uhd::tune_result_t sintonia(const char *q, const uhd::tune_request_t &r, size_t c) { pon(q, r.target_freq, c); return uhd::tune_result_t(); }

  size_t get_rx_num_channels() override { return 2; }
  size_t get_tx_num_channels() override { return 2; }
  void set_clock_source(const std::string &s, const size_t) override { if (E.radio) fprintf(E.radio, "reloj = %s\n", s.c_str()); }
  double get_master_clock_rate(size_t) override { return 184.32e6; }
  void set_time_now(const uhd::time_spec_t &t, size_t) override { clock_gettime(CLOCK_MONOTONIC, &E.t0); E.origen = t.get_real_secs(); }
  uhd::time_spec_t get_time_now(size_t) override { return uhd::time_spec_t(E.ahora()); }

  void set_rx_rate(double r, size_t c) override { E.tasa = pon("tasa_rx", r, c); }
  void set_tx_rate(double r, size_t c) override { pon("tasa_tx", r, c); }
  double get_rx_rate(size_t c) override { return da("tasa_rx", c); }
  double get_tx_rate(size_t c) override { return da("tasa_tx", c); }
  uhd::tune_result_t set_rx_freq(const uhd::tune_request_t &r, size_t c) override { return sintonia("frecuencia_rx", r, c); }
  uhd::tune_result_t set_tx_freq(const uhd::tune_request_t &r, size_t c) override { return sintonia("frecuencia_tx", r, c); }
  double get_rx_freq(size_t c) override { return da("frecuencia_rx", c); }
  double get_tx_freq(size_t c) override { return da("frecuencia_tx", c); }
  uhd::gain_range_t get_rx_gain_range(const std::string &, size_t) override { return uhd::gain_range_t(0, 37.5, 0.5); }   /* placa de 31,5 dB + 6 dB del convertidor, como suman UHD 3.15 y 4.10 */
  void set_rx_gain(double g, const std::string &, size_t c) override { pon("ganancia_rx", g, c); }
  void set_tx_gain(double g, const std::string &, size_t c) override { pon("ganancia_tx", g, c); }
  double get_rx_gain(const std::string &, size_t c) override { return da("ganancia_rx", c); }
  double get_tx_gain(const std::string &, size_t c) override { return da("ganancia_tx", c); }
  void set_rx_bandwidth(double b, size_t c) override { pon("ancho_rx", b, c); }
  void set_tx_bandwidth(double b, size_t c) override { pon("ancho_tx", b, c); }
  double get_rx_bandwidth(size_t c) override { return da("ancho_rx", c); }
  double get_tx_bandwidth(size_t c) override { return da("ancho_tx", c); }
  /* Lo que además pide rx_samples_to_file, el barrido de la imagen de campo (docker/campo) */
  std::string get_pp_string() override { return "X300 simulado"; }
  std::vector<std::string> get_rx_sensor_names(size_t) override { return {"lo_locked"}; }
  uhd::sensor_value_t get_rx_sensor(const std::string &n, size_t) override { return uhd::sensor_value_t(n, true, "locked", "unlocked"); }
  std::vector<std::string> get_mboard_sensor_names(size_t) override { return {}; }
  std::string get_rx_antenna(size_t) override { return "RX2"; }
  std::string get_tx_antenna(size_t) override { return "TX/RX"; }

  uhd::rx_streamer::sptr get_rx_stream(const uhd::stream_args_t &a) override {
    const size_t pedido = a.args.has_key("spp") ? std::stoul(a.args["spp"]) : size_t(PAQUETE);
    if (a.cpu_format != "sc16" || a.otw_format != "sc16") E.fallo("formato distinto de sc16", 0, 0);
    return std::make_shared<rx_sim>(pedido < size_t(PAQUETE) ? pedido : size_t(PAQUETE));
  }
  uhd::tx_streamer::sptr get_tx_stream(const uhd::stream_args_t &) override { return std::make_shared<tx_sim>(); }
};

struct cierre {
  ~cierre() {
    if (cola.escritor.joinable()) {
      cola.fin.store(true);
      cola.escritor.join();
    }
    if (E.huellas && (fflush(E.huellas) || ferror(E.huellas)))
      E.fallo("error al escribir huellas", 0, 0);
    fprintf(stderr, "[X300 SIM] %ld bloques transmitidos, %ld fallos, %ld valores sin escalar por 16\n", E.bloques.load(), E.fallos.load(), E.sin_escalar.load());
    if (E.radio) { fprintf(E.radio, "fallos = %ld\nsin_escalar = %ld\n", E.fallos.load(), E.sin_escalar.load()); fclose(E.radio); }
    if (E.huellas) fclose(E.huellas);
  }
} al_salir;

}  // namespace

uhd::device_addrs_t uhd::device::find(const device_addr_t &pista, device_filter_t) {
  device_addrs_t r;
  if (pista.has_key("type") && pista["type"] == "x300") r.push_back(device_addr_t("type=x300,addr=simulado"));
  return r;
}

uhd::usrp::multi_usrp::sptr uhd::usrp::multi_usrp::make(const device_addr_t &args) {
  const char *dir = getenv("NB_CAPTURA_DIR");
  if (dir) {
    E.huellas = fopen((std::string(dir) + "/huellas.txt").c_str(), "w");
    E.radio = fopen((std::string(dir) + "/radio.txt").c_str(), "w");
  }
  E.ritmo = env("NB_CAPTURA_SIN_RITMO", 0) == 0;
  if (E.ritmo && E.huellas && !cola.escritor.joinable())
    cola.escritor = std::thread(&cola_huellas::escribir, &cola);
  clock_gettime(CLOCK_MONOTONIC, &E.t0);
  if (E.radio) fprintf(E.radio, "argumentos = %s\n", args.to_string().c_str());
  fprintf(stderr, "[X300 SIM] X300 simulado con UHD real; %s\n", args.to_string().c_str());
  return std::make_shared<x300_sim>();
}
