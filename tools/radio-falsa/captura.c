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
 *  - tiempos.txt : una línea por trx_read a partir de la segunda: "<marca_de_tiempo> <ocupado_ns> <cpu_ns> <retraso_ns>".
 *      ocupado = tiempo entre que la lectura anterior devolvió sus muestras y esta llamada, es decir, lo que el hilo
 *                de radio tardó en procesar la subtrama (la presión sobre un RX OVERFLOW); cpu = lo mismo en tiempo
 *                de CPU de ese hilo (no cuenta las esperas ni las expulsiones del planificador);
 *      retraso = cuánto llegó la llamada después del instante en que las muestras pedidas ya estaban completas
 *                (negativo: llegó con margen). Se guarda en memoria y se escribe al terminar; se lee con tools/tiempos.py.
 *  - memoria.txt : "<marca_de_tiempo> <kB residentes>" del eNB cada 1000 lecturas (1 s): sirve para ver fugas.
 * NB_CAPTURA_SIN_RITMO=1: entrega las muestras sin esperar al reloj. El hilo de radio no duerme entre subtramas y la
 *   CPU trabaja a su frecuencia alta, como con el gobernador «performance» del equipo de campo. Al ritmo real, un
 *   equipo con ahorro de energía baja la frecuencia entre subtramas y los tiempos salen varias veces mayores.
 * NB_CAPTURA_PERFIL=1: muestrea cada milisegundo de CPU del hilo de radio en qué instrucción está y lo escribe en
 *   perfil.txt ("<desplazamiento>" si es del eNB, "<biblioteca>:<función>" si no). Se lee con tools/perfil.py.
 * Sin NB_CAPTURA_DIR se comporta como la radio falsa del laboratorio (descarta lo transmitido).
 *
 * No es una señal de radio real: no prueba el canal, la sincronización ni el oscilador de un módulo. */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <errno.h>
#include <inttypes.h>
#include <link.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/syscall.h>
#include <time.h>
#include <ucontext.h>
#include <unistd.h>
#include "common_lib.h"

#define MAX_MEDIDAS 200000   /* 200 s a una lectura por subtrama: más que cualquier captura */

typedef struct {
  double rate;
  int64_t ts;
  struct timespec next;
  int started;
  int sin_ritmo;
  uint32_t rng;
  FILE *huellas;
  FILE *iq;
  FILE *idx;
  int64_t desde;
  int64_t hasta;
  unsigned long escritas;
  FILE *tiempos;
  struct medida *medidas;
  size_t n_medidas;
  int64_t memoria[MAX_MEDIDAS / 1000][2];
  size_t lecturas, n_memoria;
  FILE *f_memoria;
  struct timespec fin_lectura;
  struct timespec fin_cpu;
} captura_t;

struct medida { int64_t ts; int64_t ocupado, cpu, retraso; };

static int64_t residente_kb(void) {
  long total = 0, residente = 0;
  FILE *f = fopen("/proc/self/statm", "r");
  if (!f) return 0;
  if (fscanf(f, "%ld %ld", &total, &residente) != 2) residente = 0;
  fclose(f);
  return (int64_t)residente * (sysconf(_SC_PAGESIZE) / 1024);
}

static int64_t ns_entre(const struct timespec *a, const struct timespec *b) {
  return (int64_t)(b->tv_sec - a->tv_sec) * 1000000000LL + (b->tv_nsec - a->tv_nsec);
}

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

#define MAX_MUESTRAS_PERFIL 200000
static uintptr_t perfil_pc[MAX_MUESTRAS_PERFIL];
static volatile int perfil_n;

static void perfil_muestra(int senal, siginfo_t *info, void *contexto) {
  const ucontext_t *u = (const ucontext_t *)contexto;
  (void)senal; (void)info;
  if (perfil_n < MAX_MUESTRAS_PERFIL) perfil_pc[perfil_n++] = (uintptr_t)u->uc_mcontext.gregs[REG_RIP];
}

static void perfil_iniciar(void) {   /* desde el hilo de radio: el reloj es el de CPU de ese hilo */
  struct sigaction sa;
  struct sigevent ev;
  struct itimerspec cada = { { 0, 1000000 }, { 0, 1000000 } };
  timer_t t;
  memset(&sa, 0, sizeof sa);
  sa.sa_sigaction = perfil_muestra;
  sa.sa_flags = SA_SIGINFO | SA_RESTART;
  sigaction(SIGPROF, &sa, NULL);
  memset(&ev, 0, sizeof ev);
  ev.sigev_notify = SIGEV_THREAD_ID;
  ev.sigev_signo = SIGPROF;
  ev._sigev_un._tid = (int)syscall(SYS_gettid);
  if (timer_create(CLOCK_THREAD_CPUTIME_ID, &ev, &t) != 0 || timer_settime(t, 0, &cada, NULL) != 0)
    perror("[CAPTURA] perfil");
}

static int primera_base(struct dl_phdr_info *info, size_t n, void *base) {   /* el primero es el ejecutable */
  (void)n;
  *(uintptr_t *)base = info->dlpi_addr;
  return 1;
}

static void perfil_escribir(const char *dir) {
  FILE *f = abrir(dir, "perfil.txt", "w");
  uintptr_t base = 0;
  Dl_info propio, d;
  int i;
  if (!f) return;
  dl_iterate_phdr(primera_base, &base);
  memset(&propio, 0, sizeof propio);
  dladdr(dlsym(RTLD_DEFAULT, "main"), &propio);
  for (i = 0; i < perfil_n; i++) {
    if (!dladdr((void *)perfil_pc[i], &d)) fprintf(f, "?:?\n");
    else if (propio.dli_fbase && d.dli_fbase == propio.dli_fbase) fprintf(f, "%" PRIxPTR "\n", perfil_pc[i] - base);
    else fprintf(f, "%s:%s\n", strrchr(d.dli_fname, '/') ? strrchr(d.dli_fname, '/') + 1 : d.dli_fname,
                 d.dli_sname ? d.dli_sname : "?");
  }
  fclose(f);
}

static int cp_start(openair0_device *d) { (void)d; return 0; }
static int cp_noop(openair0_device *d) { (void)d; return 0; }

static void cp_end(openair0_device *d) {
  captura_t *c = (captura_t *)d->priv;
  if (!c) return;
  if (c->huellas) { fclose(c->huellas); c->huellas = NULL; }
  if (c->iq) { fclose(c->iq); c->iq = NULL; }
  if (c->idx) { fclose(c->idx); c->idx = NULL; }
  if (c->tiempos) {
    size_t i;
    for (i = 0; i < c->n_medidas; i++)
      fprintf(c->tiempos, "%" PRId64 " %" PRId64 " %" PRId64 " %" PRId64 "\n", c->medidas[i].ts,
              c->medidas[i].ocupado, c->medidas[i].cpu, c->medidas[i].retraso);
    fclose(c->tiempos);
    c->tiempos = NULL;
  }
  if (c->f_memoria) {
    size_t i;
    for (i = 0; i < c->n_memoria; i++) fprintf(c->f_memoria, "%" PRId64 " %" PRId64 "\n", c->memoria[i][0], c->memoria[i][1]);
    fclose(c->f_memoria);
    c->f_memoria = NULL;
  }
  if (perfil_n) perfil_escribir(getenv("NB_CAPTURA_DIR"));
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
  struct timespec entrada, cpu;
  const int primera = !c->started;
  clock_gettime(CLOCK_MONOTONIC, &entrada);
  clock_gettime(CLOCK_THREAD_CPUTIME_ID, &cpu);
  if (primera) {
    c->next = entrada;
    c->started = 1;
    if (entero_env("NB_CAPTURA_PERFIL", 0)) perfil_iniciar();
  }
  c->next.tv_nsec += ns;
  while (c->next.tv_nsec >= 1000000000L) { c->next.tv_nsec -= 1000000000L; c->next.tv_sec++; }
  if (c->medidas && !primera && c->n_medidas < MAX_MEDIDAS) {
    struct medida *m = &c->medidas[c->n_medidas++];
    m->ts = c->ts;
    m->ocupado = ns_entre(&c->fin_lectura, &entrada);
    m->cpu = ns_entre(&c->fin_cpu, &cpu);
    m->retraso = ns_entre(&c->next, &entrada);
  }
  if (!c->sin_ritmo) clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &c->next, NULL);
  *pts = c->ts;
  c->ts += n;
  for (a = 0; a < cc; a++) {
    int16_t *p = (int16_t *)buff[a];
    if (!p) continue;
    for (i = 0; i < 2 * n; i++) { c->rng = c->rng * 1664525u + 1013904223u; p[i] = (int16_t)((c->rng >> 28) & 3) - 1; }
  }
  if (c->f_memoria && c->lecturas++ % 1000 == 0 && c->n_memoria < MAX_MEDIDAS / 1000) {
    c->memoria[c->n_memoria][0] = c->ts;
    c->memoria[c->n_memoria++][1] = residente_kb();
  }
  clock_gettime(CLOCK_MONOTONIC, &c->fin_lectura);
  clock_gettime(CLOCK_THREAD_CPUTIME_ID, &c->fin_cpu);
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
  c->sin_ritmo = entero_env("NB_CAPTURA_SIN_RITMO", 0) != 0;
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
    c->tiempos = abrir(dir, "tiempos.txt", "w");
    c->f_memoria = abrir(dir, "memoria.txt", "w");
    c->medidas = malloc(MAX_MEDIDAS * sizeof *c->medidas);
    if (c->medidas) memset(c->medidas, 0, MAX_MEDIDAS * sizeof *c->medidas);   /* sin fallos de página en tiempo real */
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
