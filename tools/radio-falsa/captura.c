/* nextGeNBIot: radio falsa de CAPTURA para lte-softmodem (oráculo DL, ver docs/plan.md).
 *
 * Ocupa el lugar del USRP (OAI hace dlopen("liboai_device.so")):
 *  - trx_read: entrega el mismo ruido de ±1 LSB que la radio falsa del laboratorio de Narrowcast-NB
 *    (lab/oai-fakerf/fakedev.c, semilla 12345), al ritmo real del reloj de muestreo, y avanza la marca
 *    de tiempo. Así el resultado es reproducible y comparable entre versiones.
 *  - trx_write: además de descartar la señal, guarda una HUELLA de cada bloque transmitido
 *    (FNV-1a de 64 bits sobre las muestras de la antena 0) y, si se pide, las IQ crudas de una ventana.
 *
 * Salida, en el directorio NB_CAPTURA_DIR:
 *  - huellas.txt : una línea por llamada a trx_write: "<marca_de_tiempo> <muestras> <huella_hex>"
 *  - iq.raw      : int16 I/Q intercalados de las muestras con marca en [NB_CAPTURA_DESDE, +NB_CAPTURA_MUESTRAS)
 *  - iq.idx      : "<marca_de_tiempo> <muestras>" de cada tramo guardado en iq.raw, en orden
 * Sin NB_CAPTURA_DIR se comporta como la radio falsa del laboratorio (descarta lo transmitido).
 *
 * No es una señal de radio real: no prueba el canal, la sincronización ni el oscilador de un módulo. */
#define _GNU_SOURCE
#include <errno.h>
#include <inttypes.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "common_lib.h"

typedef struct {
  double rate;
  int64_t ts;
  struct timespec next;
  int started;
  uint32_t rng;
  FILE *huellas;
  FILE *iq;
  FILE *idx;
  int64_t desde;
  int64_t hasta;
  unsigned long escritas;
} captura_t;

static uint64_t fnv1a64(const void *datos, size_t n) {
  const uint8_t *p = (const uint8_t *)datos;
  uint64_t h = 0xcbf29ce484222325ULL;
  size_t i;
  for (i = 0; i < n; i++) { h ^= p[i]; h *= 0x100000001b3ULL; }
  return h;
}

static FILE *abrir(const char *dir, const char *nombre, const char *modo) {
  char ruta[4096];
  FILE *f;
  if (snprintf(ruta, sizeof ruta, "%s/%s", dir, nombre) >= (int)sizeof ruta) return NULL;
  f = fopen(ruta, modo);
  if (!f) fprintf(stderr, "[CAPTURA] no se pudo abrir %s: %s\n", ruta, strerror(errno));
  return f;
}

static int64_t entero_env(const char *nombre, int64_t defecto) {
  const char *v = getenv(nombre);
  return (v && *v) ? (int64_t)strtoll(v, NULL, 10) : defecto;
}

static int cp_start(openair0_device *d) { (void)d; return 0; }
static int cp_noop(openair0_device *d) { (void)d; return 0; }

static void cp_end(openair0_device *d) {
  captura_t *c = (captura_t *)d->priv;
  if (!c) return;
  if (c->huellas) { fclose(c->huellas); c->huellas = NULL; }
  if (c->iq) { fclose(c->iq); c->iq = NULL; }
  if (c->idx) { fclose(c->idx); c->idx = NULL; }
  fprintf(stderr, "[CAPTURA] %lu bloques transmitidos registrados\n", c->escritas);
}

static int cp_write(openair0_device *d, openair0_timestamp ts, void **buff, int n, int ant, int flags) {
  captura_t *c = (captura_t *)d->priv;
  const int16_t *iq;
  (void)ant; (void)flags;
  if (!c || !c->huellas || n <= 0 || !buff || !buff[0]) return n;
  iq = (const int16_t *)buff[0];
  fprintf(c->huellas, "%" PRId64 " %d %016" PRIx64 "\n", (int64_t)ts, n, fnv1a64(iq, (size_t)n * 2 * sizeof(int16_t)));
  c->escritas++;
  if ((c->escritas & 1023) == 0) fflush(c->huellas);
  if (c->iq && c->idx && ts < c->hasta && ts + n > c->desde) {
    int64_t a = ts < c->desde ? c->desde : ts;
    int64_t b = ts + n > c->hasta ? c->hasta : ts + n;
    fwrite(iq + 2 * (a - ts), sizeof(int16_t), (size_t)(2 * (b - a)), c->iq);
    fprintf(c->idx, "%" PRId64 " %" PRId64 "\n", a, b - a);
  }
  return n;
}

static int cp_read(openair0_device *d, openair0_timestamp *pts, void **buff, int n, int cc) {
  captura_t *c = (captura_t *)d->priv;
  long ns = (long)((double)n / c->rate * 1e9);
  int a, i;
  if (!c->started) { clock_gettime(CLOCK_MONOTONIC, &c->next); c->started = 1; }
  c->next.tv_nsec += ns;
  while (c->next.tv_nsec >= 1000000000L) { c->next.tv_nsec -= 1000000000L; c->next.tv_sec++; }
  clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &c->next, NULL);
  *pts = c->ts;
  c->ts += n;
  for (a = 0; a < cc; a++) {
    int16_t *p = (int16_t *)buff[a];
    if (!p) continue;
    for (i = 0; i < 2 * n; i++) { c->rng = c->rng * 1664525u + 1013904223u; p[i] = (int16_t)((c->rng >> 28) & 3) - 1; }
  }
  return n;
}

static int cp_freq(openair0_device *d, openair0_config_t *cfg, int dummy) { (void)d; (void)cfg; (void)dummy; return 0; }
static int cp_gains(openair0_device *d, openair0_config_t *cfg) { (void)d; (void)cfg; return 0; }

int device_init(openair0_device *device, openair0_config_t *cfg) {
  captura_t *c = calloc(1, sizeof *c);
  const char *dir = getenv("NB_CAPTURA_DIR");
  if (!c) return -1;
  c->rate = cfg[0].sample_rate;
  c->rng = 12345;
  if (dir && *dir) {
    int64_t muestras = entero_env("NB_CAPTURA_MUESTRAS", 0);
    c->huellas = abrir(dir, "huellas.txt", "w");
    if (!c->huellas) { free(c); return -1; }
    c->desde = entero_env("NB_CAPTURA_DESDE", 0);
    c->hasta = c->desde + (muestras > 0 ? muestras : 0);
    if (muestras > 0) {
      c->iq = abrir(dir, "iq.raw", "wb");
      c->idx = abrir(dir, "iq.idx", "w");
    }
  }
  fprintf(stderr, "[CAPTURA] radio falsa: %.2f Msps, %d RX, %d TX; %s\n", c->rate / 1e6,
          cfg[0].rx_num_channels, cfg[0].tx_num_channels,
          c->huellas ? "registrando lo transmitido" : "sin NB_CAPTURA_DIR, descarta lo transmitido");
  device->priv = c;
  device->type = USRP_B200_DEV;
  device->openair0_cfg = cfg;
  device->trx_start_func = cp_start;
  device->trx_stop_func = cp_noop;
  device->trx_end_func = cp_end;
  device->trx_write_func = cp_write;
  device->trx_read_func = cp_read;
  device->trx_get_stats_func = cp_noop;
  device->trx_reset_stats_func = cp_noop;
  device->trx_set_freq_func = cp_freq;
  device->trx_set_gains_func = cp_gains;
  return 0;
}
