#!/usr/bin/env python3
"""El códec S1AP (enb/openair3/S1AP/codec_s1ap.c) contra vectores fijos y mensajes al azar.

1. Lo que manda el eNB tiene que salir, byte a byte, como lo mandaba la capa S1AP de OAI con la que se registró el SIM7000G.
2. Mensajes del MME válidos con bits cambiados, cortados o alargados, y bytes al azar, cada uno en un búfer de su tamaño
   exacto: ni accesos fuera de sitio ni fugas.

Usa el código generado que lleva la imagen de docker/asan, compilado con AddressSanitizer:

  docker run --rm --network none -v "$PWD/tests:/pruebas:ro" --entrypoint python3 nextgenbiot/asan \\
    /pruebas/fuzz_s1ap.py [mensajes por proceso] [procesos]
"""
import os
import subprocess
import sys
import tempfile

OBRA = "/opt/oai/cmake_targets/lte_build_oai/build"

PRUEBA = r"""#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "codec_s1ap.h"

static unsigned semilla;
static int azar(int n) { return rand_r(&semilla) % n; }
static int hex(const char *h, unsigned char *b)
{
  int n = 0;
  for (; h[2 * n]; n++) { unsigned v; sscanf(h + 2 * n, "%2x", &v); b[n] = (unsigned char)v; }
  return n;
}

static int fallos;
static uint8_t sale[S1_PDU_MAX];
static void es(const char *que, size_t n, const char *esperado)
{
  static uint8_t b[S1_PDU_MAX];
  if (n == (size_t)hex(esperado, b) && !memcmp(b, sale, n)) return;
  printf("%s:\n  esperado %s\n  sale     ", que, esperado);
  for (size_t k = 0; k < n; k++) printf("%02x", sale[k]);
  printf("\n");
  fallos++;
}
#define CIERTO(c) do { if (!(c)) { printf("no se cumple %s\n", #c); fallos++; } } while (0)

static s1_mensaje_t m;
static int lee(const char *h)
{
  static uint8_t b[S1_PDU_MAX];
  s1_soltar(&m);
  const int n = hex(h, b);
  return s1_descodificar(b, n, &m);
}

/* Los del MME de prueba (tools/mme-minimo): 0 S1 Setup bien, 1 mal, 2 NAS, 3 NAS con un elemento nuevo, 4 y 5 lo mismo con un
 * Initial Context Setup, 6 liberar, 7 y 8 Reset, 9 Error Indication, 10 E-RAB Setup, 11 liberar solo con el id del MME. Y 12, un aviso
 * (Paging) capturado en el MME de Open5GS con NB-IoT (docker/nucleo) */
static const char *const MME[] = {
  "20110030000003003d401509006e65787467656e62696f742d6f726163756c6f0069000b000099f90700000001000100574001ff",
  "4011000d00000200020001400041000100",
  "000b401900000300000002002d000800048006692d001a000403075501",
  "000b401f00000400000002002d000800048006692d001a00040307550103e74002abcd",
  "0009006500000600000002002d000800048006692d00420008100f4240400f4240001800170000340012450009200f807f0000020000000103075501006b000518000c000000490020000102030405060708090a0b0c0d0e0f101112131415161718191a1b1c1d1e1f",
  "0009006b00000700000002002d000800048006692d00420008100f4240400f4240001800170000340012450009200f807f0000020000000103075501006b000518000c000000490020000102030405060708090a0b0c0d0e0f101112131415161718191a1b1c1d1e1f03e74002abcd",
  "0017001200000200630006002d8006692d0002400120",
  "000e000d0000020002000130005c000100",
  "000e00180000020002000130005c000c4000005b0006602d8006692d",
  "000f00080000010002000130",
  "0005002c00000300000002002d000800048006692d0010001700001100120c0009200f807f0000020000000203075501",
  "0017000e00000200630002402d0002000120",
  "000a4027000004005040020040002b40060010c00000ad006d400100002e400b00002f40060099f9070001",
  NULL};

/* Capturados en el MME de prueba con la capa de OAI, salvo los que dicen lo contrario */
static void vectores(void)
{
  uint8_t nas[64];
  const s1_celda_t c = {s1_plmn(999, 70, 2), 1, 0xe00, 2, "Narrowcast-NB-eNB"};
  s1_celda_t anonima = c;
  es("S1 Setup Request", s1_cod_setup(sale, &c),
     "00110036000004003b00080099f9070000e000003c401308004e6172726f77636173742d4e422d654e42004000070000004099f9070089400140");
  anonima.nombre = NULL;
  CIERTO(s1_cod_setup(sale, &anonima) > 0);

  s1_inicial_t i = {.enb = 0x06692d, .causa = 3};
  i.nas = (s1_nas_t){nas, hex("07417108099907000000001002e0e000050201d011", nas)};
  es("Initial UE Message", s1_cod_inicial(sale, &c, &i),
     "000c0040000005000800048006692d001a00161507417108099907000000001002e0e000050201d011004300060099f9070001006440080099f90700e000000086400130");
  i.enb = 0x6fe0dc; i.hay_gummei = 1; i.g_plmn = s1_plmn(999, 70, 2); i.g_grupo = 0x8001; i.g_mmec = 0x5a;
  es("con GUMMEI", s1_cod_inicial(sale, &c, &i),
     "000c004b00000600080004806fe0dc001a00161507417108099907000000001002e0e000050201d011004300060099f9070001006440080099f90700e000000086400130004b00070099f90780015a");
  i.enb = 0x06692d; i.hay_tmsi = 1; i.mmec = 0x5a; i.m_tmsi = 0xc1234561;
  es("con S-TMSI y GUMMEI", s1_cod_inicial(sale, &c, &i),
     "000c0055000007000800048006692d001a00161507417108099907000000001002e0e000050201d011004300060099f9070001006440080099f90700e000000086400130006000061680c1234561004b00070099f90780015a");
  i.causa = 5; i.hay_tmsi = i.hay_gummei = 0;
  es("delay-TolerantAccess", s1_cod_inicial(sale, &c, &i),
     "000c0040000005000800048006692d001a00161507417108099907000000001002e0e000050201d011004300060099f9070001006440080099f90700e000000086400180");

  const s1_nas_t sube = {nas, hex("074e0211223344556677", nas)};
  es("Uplink NAS Transport", s1_cod_nas(sale, &c, 45, 0x06692d, sube),
     "000d403600000500000002002d000800048006692d001a000b0a074e0211223344556677006440080099f90700e00000004340060099f9070001");
  es("UE Context Release Request", s1_cod_pide_liberar(sale, 45, 0x06692d, 0), "0012001700000300000002002d000800048006692d0002400202a0");
  es("UE Context Release Request por inactividad", s1_cod_pide_liberar(sale, 45, 0x06692d, 1), "0012001700000300000002002d000800048006692d000240020280");
  es("UE Context Release Complete", s1_cod_liberado(sale, 45, 0x06692d), "2017001100000200004002002d000840048006692d");
  const s1_portador_t p = {.id = 5, .teid = 0xca6fe0dd, .bits = 32, .dir = {127, 0, 0, 1}};
  es("Initial Context Setup Response", s1_cod_contexto(sale, 45, 0x06692d, &p, 1),
     "2009002400000300004002002d000840048006692d0033400f000032400a0a1f7f000001ca6fe0dd");

  /* Los que la capa anterior no mandaba bien o no tenía: se comprueban contra el descodificador de asn1c y a mano */
  CIERTO(s1_cod_liberado(sale, 0xFFFFFFFFu, 0xFFFFFF) > 0);
  es("Reset Acknowledge", s1_cod_reiniciado(sale, NULL, 0), "200e0003000000");
  const s1_par_t dos[2] = {{1, 1, 0x06692d, 45}, {0, 1, 0, 7}};
  es("Reset Acknowledge de dos", s1_cod_reiniciado(sale, dos, 2), "200e0018000001005d401101005b4006602d8006692d005b40024007");
  const uint8_t ids[2] = {6, 7};
  es("E-RAB Setup Response", s1_cod_portadores_no(sale, 45, 0x06692d, ids, 2),
     "2005002400000300004002002d000840048006692d001d400f01002340030c0640002340030e0640");
  es("Error Indication", s1_cod_error(sale, 45, 0x06692d), "000f401700000300004002002d000840048006692d0002400201e0");
  static uint8_t largo[8188];
  CIERTO(s1_cod_nas(sale, &c, 1, 2, (s1_nas_t){largo, sizeof(largo)}) > sizeof(largo));

  /* Del MME */
  CIERTO(lee(MME[2]) == 0 && m.tipo == S1_NAS && m.id.enb == 0x06692d && m.id.mme == 45 && m.nas.n == 3 && m.nas.p[1] == 0x55);
  CIERTO(lee(MME[3]) == 0 && m.tipo == S1_NAS && m.nas.n == 3);                        /* trae un elemento desconocido */
  CIERTO(lee(MME[4]) == 0 && m.tipo == S1_CONTEXTO && m.n_portadores == 1 && m.portador[0].id == 5 && m.portador[0].teid == 1 &&
         m.portador[0].bits == 32 && m.portador[0].dir[3] == 2 && m.portador[0].nas.n == 3);
  CIERTO(lee(MME[6]) == 0 && m.tipo == S1_LIBERAR && m.id.hay_enb && m.id.enb == 0x06692d && m.id.mme == 45);
  CIERTO(lee(MME[7]) == 0 && m.tipo == S1_REINICIO && m.n_reinicio == 0);
  CIERTO(lee(MME[8]) == 0 && m.n_reinicio == 1 && m.reinicio[0].enb == 0x06692d && m.reinicio[0].mme == 45);
  CIERTO(lee(MME[10]) == 0 && m.tipo == S1_PORTADORES && m.portador[0].id == 6 && m.portador[0].teid == 2 && m.portador[0].nas.n == 3);
  CIERTO(lee(MME[11]) == 0 && m.tipo == S1_LIBERAR && !m.id.hay_enb && m.id.mme == 45);
  CIERTO(lee(MME[12]) == 0 && m.tipo == S1_AVISO && m.indice == 1 && m.mmec == 1 && m.m_tmsi == 0xc00000ad && m.n_zonas == 1 &&
         m.zona[0].tac == 1 && !memcmp(m.zona[0].plmn.b, c.plmn.b, 3));
  CIERTO(lee("001d4003000000") == 0 && m.tipo == S1_OTRO && m.procedimiento == 29);    /* sin atender, pero sin caerse */
  CIERTO(lee("000b400e000002000800048006692d001a000403075501") == -1);                 /* falta el MME-UE-S1AP-ID */
  CIERTO(lee("") == -1);
}


int main(int argc, char **argv)
{
  const long total = atol(argv[1]);
  long buenos[16] = {0};
  static volatile unsigned suma;
  static unsigned char b[S1_PDU_MAX + 300];
  int cuantos = 0;
  (void)argc;
  semilla = (unsigned)atoi(argv[2]);
  vectores();
  while (MME[cuantos]) {
    if (lee(MME[cuantos]) != 0) { printf("no se entiende %s\n", MME[cuantos]); fallos++; }
    cuantos++;
  }
  for (long i = 0; i < total; i++) {
    int n;
    if (azar(5) == 0) {
      n = 1 + azar(azar(8) ? 60 : 3000);
      for (int k = 0; k < n; k++) b[k] = (unsigned char)azar(256);
    } else {
      n = hex(MME[azar(cuantos)], b);
      if (azar(4) == 0) for (int extra = azar(200); extra > 0; extra--) b[n++] = (unsigned char)azar(256);
      for (int c = azar(5); c > 0; c--) b[azar(n)] ^= (unsigned char)(1 << azar(8));
      if (azar(5) == 0) n = 1 + azar(n);
    }
    unsigned char *p = malloc((size_t)n);
    memcpy(p, b, (size_t)n);
    if (s1_descodificar(p, (size_t)n, &m) == 0) {
      buenos[m.tipo]++;
      for (unsigned k = 0; k < m.nas.n; k++) suma += m.nas.p[k];
      if (m.n_portadores < 0 || m.n_portadores > S1_MAX_PORTADORES || m.n_reinicio < 0 || m.n_reinicio > S1_MAX_REINICIO) return printf("fuera de margen\n"), 1;
      for (int k = 0; k < m.n_portadores; k++) {
        if (m.portador[k].bits > 160) return printf("dirección de %d bits\n", m.portador[k].bits), 1;
        for (unsigned j = 0; j < m.portador[k].nas.n; j++) suma += m.portador[k].nas.p[j];
      }
      if (m.tipo == S1_AVISO && (m.indice > 1023 || m.n_zonas < 1 || m.n_zonas > S1_MAX_ZONAS)) return printf("aviso imposible\n"), 1;
      if (m.tipo == S1_REINICIO && !s1_cod_reiniciado(sale, m.reinicio, m.n_reinicio)) return printf("Reset sin respuesta\n"), 1;
    }
    s1_soltar(&m);
    free(p);
  }
  printf("semilla %s: %ld mensajes, %d fallos; buenos por tipo:", argv[2], total, fallos);
  for (int k = 0; k <= S1_AVISO; k++) { printf(" %ld", buenos[k]); if (total >= 10000 && buenos[k] < 20) fallos++; }
  printf("\n");
  fflush(stdout); /* antes de que LeakSanitizer corte la salida */
  return fallos != 0;
}
"""


def main():
    total = sys.argv[1] if len(sys.argv) > 1 else "1000000"
    procesos = int(sys.argv[2]) if len(sys.argv) > 2 else 4
    with tempfile.TemporaryDirectory() as tmp:
        fuente, binario = os.path.join(tmp, "f.c"), os.path.join(tmp, "f")
        with open(fuente, "w", encoding="utf-8") as f:
            f.write(PRUEBA)
        subprocess.run(["gcc", "-std=gnu99", "-O1", "-g", "-w", "-fsanitize=address", "-DASN1_MINIMUM_VERSION=924",
                        "-I/opt/oai/openair3/S1AP", fuente, "%s/libS1AP_LIB.a" % OBRA, "-lm", "-o", binario], check=True)
        entorno = dict(os.environ, ASAN_OPTIONS="detect_leaks=1:allocator_may_return_null=1")
        hijos = [subprocess.Popen([binario, total, str(s)], env=entorno) for s in range(1, procesos + 1)]
        return max([abs(h.wait()) for h in hijos])


if __name__ == "__main__":
    sys.exit(main())
