"""nextGeNBIot E4b: prueba del lector de la sección NB_IoT_ajustes (enb_config.c) sin arrancar el eNB.

Compila el bloque real del lector con libconfig y nb_ajustes.c. AssertFatal se sustituye por un salto que
registra el motivo, para comprobar también los errores. Requiere gcc y libconfig (como la imagen de OAI).
Compatible con Python 3.5 (Ubuntu 16.04).
"""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[2]
fuente = (root / "openair2/ENB_APP/enb_config.c").read_text(encoding="latin1")
inicio = fuente.index("/* nextGeNBIot E4b: seccion opcional NB_IoT_ajustes")
fin = fuente.index("#define ENB_CONFIG_STRING_ACTIVE_ENBS")
bloque = fuente[inicio:fin]

prueba = r"""
#include <assert.h>
#include <setjmp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <libconfig.h>
#include "nb_ajustes.h"
static jmp_buf fallo;
static char motivo[512];
#define AssertFatal(cond, ...) do { if (!(cond)) { snprintf(motivo, sizeof motivo, __VA_ARGS__); longjmp(fallo, 1); } } while (0)
""" + bloque + r"""
static nb_ajustes_t por_defecto;

static int leer(const char *texto) {
  static config_t c;
  volatile int r = 0;
  config_init(&c);
  if (!config_read_string(&c, texto)) { fprintf(stderr, "libconfig: %s\n", config_error_text(&c)); exit(2); }
  nb_ajustes_vigentes = por_defecto;
  motivo[0] = 0;
  nb_aj_archivo = "prueba.conf";
  if (setjmp(fallo)) r = 1; else nb_ajustes_leer(&c);
  config_destroy(&c);
  return r;
}

int main(void) {
  const nb_ajustes_t *a = &nb_ajustes_vigentes;
  por_defecto = nb_ajustes_vigentes;

  /* Valores de campo por defecto (fix21) */
  assert(a->opmode == 3 && a->lte_crs == 0 && a->rel13_5 == 1 && a->tx_shift == 2 && a->tx_lead4 == 1);
  assert(a->ul_1807 == 1 && a->ul_cfo == 0 && a->turbo2 == 1 && a->ul_en_nprach == 0 && a->ul_adaptativa == 0 && a->ul_dump == NULL);
  assert(a->uss_g8 == 1 && a->cp_ciot == 1 && a->msg3_mcs == 2);
  assert(!a->fake_msg1_def && !a->fake_msg1b_def && !a->fake_msg3);

  /* Sin la sección: no cambia nada */
  assert(leer("Active_eNBs = ( \"x\" );") == 0);
  assert(memcmp(a, &por_defecto, sizeof *a) == 0);

  /* Sección completa */
  assert(leer("NB_IoT_ajustes = { modo_operacion = \"inband\"; crs_lte = true; sib_rel13_5 = false; tx_escala = 0;"
              " tx_adelanto_4 = false; ul_msg3_1807 = false; ul_cfo_hz = 1.5; ul_en_nprach = true; ul_adaptativa = true; ul_turbo2 = false;"
              " uss_g8 = false; cp_ciot = false; msg3_mcs = 4;"
              " depuracion = { volcado_ul = \"/iq/ul.iq\"; volcado_ul_max = 30000; };"
              " pruebas = { msg1_falso = 15000; msg1b_falso = 10485759; hsfn_inicial = 1021; msg3_falso = true; }; };") == 0);
  assert(a->opmode == 0 && a->lte_crs == 1 && a->rel13_5 == 0 && a->tx_shift == 0 && a->tx_lead4 == 0);
  assert(a->ul_1807 == 0 && a->ul_cfo == 1.5 && a->ul_en_nprach == 1 && a->ul_adaptativa == 1 && a->turbo2 == 0 && strcmp(a->ul_dump, "/iq/ul.iq") == 0);
  assert(a->ul_dump_max == 30000);
  assert(a->uss_g8 == 0 && a->cp_ciot == 0 && a->msg3_mcs == 4);
  assert(a->fake_msg1_def && a->fake_msg1 == 15000 && a->fake_msg1b_def && a->fake_msg1b == 10485759 && a->hsfn_inicial == 1021 && a->fake_msg3);

  /* Solo la prueba de acceso del oráculo DL: lo demás queda como en campo */
  assert(leer("NB_IoT_ajustes = { pruebas = { msg1_falso = 15000; msg3_falso = true; }; };") == 0);
  assert(a->fake_msg1_def && a->fake_msg1 == 15000 && a->fake_msg3 && !a->fake_msg1b_def);
  assert(a->opmode == 3 && a->tx_shift == 2);

  /* Receptor de subida (E6b): el nuevo por defecto, con vuelta atrás al de campo */
  assert(a->ul_receptor == 1);
  assert(leer("NB_IoT_ajustes = { ul_receptor = \"heredado\"; };") == 0 && a->ul_receptor == 0);
  assert(leer("NB_IoT_ajustes = { ul_receptor = \"ambos\"; };") == 0 && a->ul_receptor == 2);
  assert(leer("NB_IoT_ajustes = { ul_receptor = \"otro\"; };") == 1 && strstr(motivo, "nuevo, heredado o ambos"));

  /* Un CFO entero también vale */
  assert(leer("NB_IoT_ajustes = { ul_cfo_hz = -12; };") == 0 && a->ul_cfo == -12.0);

  /* Errores que deben detener el arranque */
  assert(leer("NB_IoT_ajustes = { tx_escla = 2; };") == 1 && strstr(motivo, "clave desconocida NB_IoT_ajustes.tx_escla"));
  assert(leer("NB_IoT_ajustes = { pruebas = { msg2_falso = 1; }; };") == 1 && strstr(motivo, "pruebas.msg2_falso"));
  assert(leer("NB_IoT_ajustes = { tx_escala = 6; };") == 1 && strstr(motivo, "fuera de rango"));
  assert(leer("NB_IoT_ajustes = { msg3_mcs = -1; };") == 1 && strstr(motivo, "fuera de rango"));
  assert(leer("NB_IoT_ajustes = { crs_lte = 1; };") == 1 && strstr(motivo, "true o false"));
  assert(leer("NB_IoT_ajustes = { tx_escala = \"2\"; };") == 1 && strstr(motivo, "entero"));
  assert(leer("NB_IoT_ajustes = { modo_operacion = \"otro\"; };") == 1 && strstr(motivo, "inband, guardband o standalone"));
  assert(leer("NB_IoT_ajustes = ( 1, 2 );") == 1 && strstr(motivo, "grupo"));
  assert(leer("NB_IoT_ajustes = { pruebas = { hsfn_inicial = 1024; }; };") == 1 && strstr(motivo, "fuera de rango"));
  /* Lo que E4c quitó ya no se acepta: una configuración vieja falla en vez de ignorarse */
  assert(leer("NB_IoT_ajustes = { fix16 = true; };") == 1 && strstr(motivo, "clave desconocida NB_IoT_ajustes.fix16"));
  assert(leer("NB_IoT_ajustes = { experimentos = { rar_todos = true; }; };") == 1 && strstr(motivo, "experimentos"));
  puts("ajustes PASS");
  return 0;
}
"""

with tempfile.TemporaryDirectory() as tmp:
    c = Path(tmp) / "ajustes.c"
    exe = Path(tmp) / "ajustes"
    c.write_text(prueba, encoding="utf8")
    subprocess.check_call(["gcc", "-std=gnu99", "-Wall", "-Wextra", "-Werror", "-I", str(root / "common/utils"),
                           str(c), str(root / "common/utils/nb_ajustes.c"), "-lconfig", "-o", str(exe)])
    subprocess.check_call([str(exe)])
