/* nextGeNBIot: el equipo de radio y el hilo que lo atiende. El bucle es nb/radio; aquí está lo que depende del sistema: el
 * controlador (un liboai_device.so con la interfaz de common_lib.h, el del USRP o uno de las pruebas), la prioridad de
 * tiempo real y el registro. */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <pthread.h>
#include <sched.h>
#include <semaphore.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>
#include "assertions.h"
#include "common_lib.h"
#include "MAC_NB/mac_nb.h"
#include "nb_ajustes.h"
#include "nb_config.h"
#include "nb_control.h"
#include "nb_radio.h"
#include "PHY/heredado_nb.h"
#include "nb_registro.h"
#include "radio_nb.h"

void idft128(int16_t *x, int16_t *y, int escala);   /* PHY/TOOLS/lte_dfts.c */
void idft512(int16_t *x, int16_t *y, int escala);

static openair0_config_t equipo_cfg[MAX_CARDS];
static openair0_device equipo;
static nb_radio_equipo_t radio;
static sem_t salida;                    /* hay MME, o hay que irse sin emitir */
static pthread_t hilo;
static const char *fallo;               /* por qué ha acabado el hilo, si no se le ha pedido */

static int leer(void *quien, int64_t *marca, int32_t *iq, int n)
{
  openair0_device *d = quien;
  void *antena[1] = {iq};
  openair0_timestamp t = 0;
  const int leidas = d->trx_read_func(d, &t, antena, n, 1);
  *marca = t;
  return leidas;
}
static int emitir(void *quien, int64_t marca, int32_t *iq, int n)
{
  openair0_device *d = quien;
  void *antena[1] = {iq};
  return d->trx_write_func(d, marca, antena, n, 1, 1);
}
static void registro(int nivel, const char *linea)
{
  if (nivel == NB_RADIO_ERROR) LOG_E(PHY, "%s\n", linea);
  else if (nivel == NB_RADIO_INFO) LOG_I(PHY, "%s\n", linea);
  else printf("%s\n", linea);
}

static void abrir_equipo(int reloj_externo)
{
  const nb_config_t *c = nb_config();
  const int estrecho = c->N_RB_DL == 6;
  static char sin_archivo[1];
  for (int i = 0; i < MAX_CARDS; i++) {
    openair0_config_t *e = &equipo_cfg[i];
    e->num_rb_dl = c->N_RB_DL;
    e->sample_rate = estrecho ? 1.92e6 : 7.68e6;
    e->samples_per_frame = estrecho ? 19200 : 76800;
    e->tx_bw = e->rx_bw = estrecho ? 1.5e6 : 2.5e6;
    e->duplex_mode = duplex_mode_FDD;
    e->clock_source = reloj_externo ? external : internal;
    e->tx_num_channels = e->rx_num_channels = 1;
    e->configFilename = sin_archivo;
    e->tx_freq[0] = c->downlink_frequency;
    e->rx_freq[0] = (double)c->downlink_frequency + c->uplink_frequency_offset;
    for (int j = 0; j < 4; j++) {
      e->autocal[j] = 1;
      e->tx_gain[j] = c->tx_gain;
      e->rx_gain[j] = c->rx_gain;
    }
  }
  equipo_cfg[0].log_level = c->nivel[NB_REG_GLOBAL];
  printf("Radio: tx_gain %d, rx_gain %d, tx_freq %.0f, rx_freq %.0f\n", c->tx_gain, c->rx_gain, equipo_cfg[0].tx_freq[0],
         equipo_cfg[0].rx_freq[0]);

  void *b = dlopen("liboai_device.so", RTLD_LAZY);
  oai_device_initfunc_t iniciar = b ? (oai_device_initfunc_t)dlsym(b, "device_init") : NULL;
  equipo.host_type = BBU_HOST;
  if (!iniciar) fprintf(stderr, "liboai_device.so: %s\n", dlerror());
  if (!iniciar || iniciar(&equipo, equipo_cfg) < 0) {
    printf("Exiting, cannot initialize rf device\n");
    exit(-1);
  }
}

void radio_nb_abrir(int reloj_externo)
{
  static const nb_radio_heredado_t heredado = {heredado_empezar, heredado_subtrama, heredado_resultado, heredado_activo};
  const nb_config_t *c = nb_config();
  const nb_ajustes_t *a = nb_ajustes();
  AssertFatal(c->nb_antennas_tx == 1 && c->nb_antenna_ports == 1,
              "nextGeNBIot: la bajada NB-IoT solo admite una antena (nb_antennas_tx = %d, nb_antenna_ports = %d)\n",
              c->nb_antennas_tx, c->nb_antenna_ports);
  const nb_radio_config_t r = {
    .n_rb = c->N_RB_DL, .pci = c->Nid_cell,
    .modo = a->opmode, .crs_lte = a->lte_crs, .rel13_5 = a->rel13_5, .tx_escala = a->tx_shift,
    .adelanto = a->tx_lead4 ? 4 : 3, .hsfn_inicial = a->hsfn_inicial, .ul_en_nprach = a->ul_en_nprach,
    .nuevo = a->ul_receptor != 0, .heredado = a->ul_receptor != 1 ? &heredado : NULL,
    .volcado = a->ul_dump, .volcado_max = a->ul_dump_max,
  };
  const nb_radio_entorno_t e = {mac_nb_turno, registro, c->N_RB_DL == 6 ? idft128 : idft512};
  if (r.heredado) heredado_iniciar(c->Nid_cell);
  AssertFatal(nb_radio_configurar(&r, &e) == 0, "nextGeNBIot: celda NB-IoT no válida (PCI %d, %d PRB, modo %d)\n", r.pci, r.n_rb,
              r.modo);
  abrir_equipo(reloj_externo);
  /* el controlador fija el adelanto y la escala según el equipo */
  radio = (nb_radio_equipo_t){&equipo, leer, emitir, equipo_cfg[0].tx_sample_advance, equipo_cfg[0].iq_txshift};
}

/* Prioridad máxima: una subtrama que llega tarde se pierde */
static int tiempo_real(void)
{
  struct sched_param p = {.sched_priority = sched_get_priority_max(SCHED_FIFO)};
  const int error = pthread_setschedparam(pthread_self(), SCHED_FIFO, &p);
  if (error) {
    fprintf(stderr, "pthread_setschedparam: %s\n", strerror(error));
    return -1;
  }
  LOG_I(HW, "Hilo de radio: SCHED_FIFO, prioridad %d\n", p.sched_priority);
  return 0;
}

static void *bucle(void *nada)
{
  (void)nada;
  const char *motivo = "sin prioridad de tiempo real";
  if (tiempo_real() != 0) goto fin;
  LOG_N(HW, "La radio espera al MME\n");
  while (sem_wait(&salida) != 0) { /* una señal */ }
  if (oai_exit) return NULL;
  motivo = equipo.trx_start_func(&equipo) == 0 ? nb_radio_correr(&radio, &oai_exit) : "el equipo de radio no arranca";
fin:
  if (motivo) {
    fallo = motivo;
    nb_control_parar();
  }
  return NULL;
}

void radio_nb_lanzar(void)
{
  sem_init(&salida, 0, 0);
  AssertFatal(pthread_create(&hilo, NULL, bucle, NULL) == 0, "no se puede crear el hilo de radio\n");
  pthread_setname_np(hilo, "radio");
}
void radio_nb_empezar(void) { sem_post(&salida); }

const char *radio_nb_cerrar(void)
{
  struct timespec t;
  sem_post(&salida);
  clock_gettime(CLOCK_REALTIME, &t);
  t.tv_sec += 3;
  if (pthread_timedjoin_np(hilo, NULL, &t) != 0) fallo = "el hilo de radio no termina";   /* y aun así, que el equipo calle */
  if (equipo.trx_end_func) equipo.trx_end_func(&equipo);
  return fallo;
}
