/* nextGeNBIot (2026): programa principal del eNB. Lee la configuración, crea las tareas y el hilo de radio y espera a que se
 * le pida terminar (Ctrl-C, SIGTERM o un error). */
#include <getopt.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/mman.h>
#include <unistd.h>
#include <fcntl.h>
#include "PHY/defs.h"
#include "PHY_INTERFACE/defs.h"
#include "UTIL/LOG/log.h"
#include "assertions.h"
#include "create_tasks.h"
#include "intertask_interface.h"
#include "intertask_interface_init.h"
#include "MAC_NB/mac_nb.h"
#include "nb_config_oai.h"
#include "radio_nb.h"
#include "system.h"

volatile int oai_exit = 0;
static int ha_fallado;

/* Variables que RLC, PDCP, GTP y el registro de OAI esperan encontrar */
unsigned char NB_eNB_INST = 1, NB_INST = 1;
MAC_xface *mac_xface;
double cpuf;
int otg_enabled = 0;

void exit_fun(const char *motivo)
{
  if (motivo) {
    __atomic_store_n(&ha_fallado, 1, __ATOMIC_RELAXED);
    printf("%s %s() Exiting OAI softmodem: %s\n", __FILE__, __func__, motivo);
  }
  oai_exit = 1;
  radio_nb_cerrar();
  sleep(1);                              /* que los demás hilos vean oai_exit */
  itti_terminate_tasks(TASK_UNKNOWN);    /* no vuelve */
}

/* Recibe el aviso de que el S1 Setup ha acabado */
void *l2l1_task(void *nada)
{
  itti_set_task_real_time(TASK_L2L1);
  itti_mark_task_ready(TASK_L2L1);
  while (!oai_exit) {
    MessageDef *m = NULL;
    itti_receive_msg(TASK_L2L1, &m);
    switch (ITTI_MSG_ID(m)) {
    case INITIALIZE_MESSAGE:
      radio_nb_empezar();
      break;
    case TERMINATE_MESSAGE:
      oai_exit = 1;
      itti_exit_task();
      break;
    default:
      LOG_E(EMU, "Received unexpected message %s\n", ITTI_MSG_NAME(m));
      break;
    }
    AssertFatal(itti_free(ITTI_MSG_ORIGIN_ID(m), m) == EXIT_SUCCESS, "Failed to free memory\n");
  }
  return nada;
}

/* Que la CPU no entre en estados de bajo consumo, de los que tarda en salir: vale mientras el archivo siga abierto */
static void sin_ahorro(void)
{
  const int32_t us = 0;
  const int f = open("/dev/cpu_dma_latency", O_RDWR);
  if (f >= 0 && write(f, &us, sizeof us) == sizeof us) printf("# /dev/cpu_dma_latency set to %dus\n", us);
}

static void uso(void)
{
  printf("Uso: lte-softmodem -O ARCHIVO.conf [--external-clock]\n"
         "  -O ARCHIVO         configuración (docs/configuracion.md)\n"
         "  --external-clock   el equipo de radio usa una referencia de reloj externa\n"
         "  -S                 se acepta y no hace nada\n");
}

static void registro(void)
{
  const nb_config_t *c = nb_config();
  static const struct { int componente, cual; } deconf[] = {
    {HW, NB_REG_HW}, {PHY, NB_REG_PHY}, {MAC, NB_REG_MAC}, {RLC, NB_REG_RLC}, {PDCP, NB_REG_PDCP}, {RRC, NB_REG_RRC},
    {UDP_, NB_REG_UDP}, {GTPU, NB_REG_GTPU}, {OSA, NB_REG_OSA},
  };
  set_glog(c->nivel[NB_REG_GLOBAL], c->detalle[NB_REG_GLOBAL]);
  for (size_t i = 0; i < sizeof deconf / sizeof *deconf; i++)
    set_comp_log(deconf[i].componente, c->nivel[deconf[i].cual], c->detalle[deconf[i].cual], 1);
  set_comp_log(EMU, LOG_INFO, LOG_MED, 1);
  set_comp_log(S1AP, LOG_DEBUG, LOG_HIGH, 1);
  set_comp_log(SCTP, LOG_INFO, LOG_HIGH, 1);
  set_comp_log(ENB_APP, LOG_INFO, LOG_HIGH, 1);
  log_set_instance_type(LOG_INSTANCE_ENB);
}

int main(int argc, char **argv)
{
  static const struct option largas[] = {{"external-clock", no_argument, NULL, 'e'}, {NULL, 0, NULL, 0}};
  const char *conf = NULL;
  int reloj_externo = 0;

  start_background_system();             /* antes de crear hilos: el proceso con el que se lanzan órdenes al sistema */
  sin_ahorro();
  logInit();
  for (int o; (o = getopt_long(argc, argv, "O:Sh", largas, NULL)) != -1;) {
    if (o == 'O') conf = optarg;
    else if (o == 'e') reloj_externo = 1;
    else if (o != 'S') {
      uso();
      return EXIT_FAILURE;
    }
  }
  AssertFatal(conf, "Please provide a configuration file\n");
  nb_config_arrancar(conf);              /* si tiene un error, el programa termina aquí diciendo cuál */
  registro();
  cpuf = get_cpu_freq_GHz();

  itti_init(TASK_MAX, THREAD_MAX, MESSAGES_ID_MAX, tasks_info, messages_info, messages_definition_xml, NULL);
  mac_xface = calloc(1, sizeof *mac_xface);
  AssertFatal(mac_xface, "sin memoria\n");
  mac_xface->macphy_exit = &exit_fun;
  mac_nb_l2_iniciar();
  radio_nb_abrir(reloj_externo);         /* antes que las tareas: el RRC le da la configuración del acceso */
  if (create_tasks(1, 0) < 0) {
    printf("cannot create ITTI tasks\n");
    return EXIT_FAILURE;
  }
  mlockall(MCL_CURRENT | MCL_FUTURE);
  radio_nb_lanzar();

  printf("TYPE <CTRL-C> TO TERMINATE\n");
  itti_wait_tasks_end();
  oai_exit = 1;
  radio_nb_esperar();
  radio_nb_cerrar();
  logClean();
  return __atomic_load_n(&ha_fallado, __ATOMIC_RELAXED) ? EXIT_FAILURE : EXIT_SUCCESS;
}
