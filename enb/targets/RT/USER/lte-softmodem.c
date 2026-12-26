/* nextGeNBIot (2026): programa principal del eNB. Lee la configuración, prepara la celda, crea el hilo de radio y se queda con el
 * control (nb/control) hasta que se le pide parar: Ctrl-C, SIGTERM o un fallo de la radio. */
#include <fcntl.h>
#include <getopt.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/mman.h>
#include <unistd.h>
#include "assertions.h"
#include "MAC_NB/mac_nb.h"
#include "nb_config.h"
#include "nb_control.h"
#include "nb_registro.h"
#include "radio_nb.h"
#include "RRC/NB/si_nb.h"

volatile int oai_exit = 0;

/* De la capa física de OAI, si se queda sin memoria al arrancar */
void exit_fun(const char *motivo) { AssertFatal(0, "%s\n", motivo); }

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

static void configurar(const char *archivo)
{
  char error[600];
  if (nb_config_leer(archivo, &nb_config_vigente, &nb_ajustes_vigentes, error, sizeof error)) {
    fprintf(stderr, "[CONFIG] %s\n", error);
    exit(EXIT_FAILURE);
  }
  if (nb_config()->claves_sin_efecto)
    printf("[CONFIG] %d claves del .conf no hacen nada en este eNB (de LTE o de funciones quitadas)\n", nb_config()->claves_sin_efecto);
  nb_ajustes_registrar();
}

static void registro(void)
{
  const nb_config_t *c = nb_config();
  static const struct { nb_log_capa_t capa; int cual; } deconf[] = {{HW, NB_REG_HW}, {PHY, NB_REG_PHY}, {MAC, NB_REG_MAC}, {RRC, NB_REG_RRC}};
  nb_log_tope(c->nivel[NB_REG_GLOBAL], c->detalle[NB_REG_GLOBAL]);
  for (size_t i = 0; i < sizeof deconf / sizeof *deconf; i++)
    nb_log_de_capa(deconf[i].capa, c->nivel[deconf[i].cual], c->detalle[deconf[i].cual]);
}

int main(int argc, char **argv)
{
  static const struct option largas[] = {{"external-clock", no_argument, NULL, 'e'}, {NULL, 0, NULL, 0}};
  const char *conf = NULL;
  int reloj_externo = 0;

  sin_ahorro();
  for (int o; (o = getopt_long(argc, argv, "O:Sh", largas, NULL)) != -1;) {
    if (o == 'O') conf = optarg;
    else if (o == 'e') reloj_externo = 1;
    else if (o != 'S') {
      uso();
      return EXIT_FAILURE;
    }
  }
  AssertFatal(conf, "Please provide a configuration file\n");
  configurar(conf);                      /* si tiene un error, el programa termina aquí diciendo cuál */
  registro();

  nb_control_abrir(radio_nb_empezar);    /* lo primero: el controlador de la radio crea hilos */
  radio_nb_abrir(reloj_externo);
  nb_si_iniciar();
  mac_nb_configurar();                   /* con la radio abierta, porque le da la configuración del acceso */
  mlockall(MCL_CURRENT | MCL_FUTURE);
  radio_nb_lanzar();

  printf("TYPE <CTRL-C> TO TERMINATE\n");
  nb_control_correr();
  oai_exit = 1;
  const char *fallo = radio_nb_cerrar();
  if (fallo) fprintf(stderr, "\nLa radio ha fallado: %s\nExiting execution\n", fallo);
  return fallo ? EXIT_FAILURE : EXIT_SUCCESS;
}
