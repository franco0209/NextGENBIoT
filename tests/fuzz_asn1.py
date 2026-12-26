#!/usr/bin/env python3
"""Mensajes al azar contra los decodificadores ASN.1 de lo que manda el módem (UL-CCCH-NB y UL-DCCH-NB).

Usa el código generado que lleva la imagen de docker/asan, compilado con AddressSanitizer. Parte de mensajes válidos con
bits cambiados, cortados o alargados, y de bytes al azar; cada uno en un búfer de su tamaño exacto. Se pasa
por el códec del RRC (enb/openair2/RRC/NB/codec_nb.c): no puede haber accesos fuera de sitio ni fugas (O44), ni valores imposibles.
Cuenta además cuántos NAS recibidos no se pueden codificar de bajada; es informativo.

  docker run --rm --network none -v "$PWD/tests:/pruebas:ro" --entrypoint python3 nextgenbiot/asan \\
    /pruebas/fuzz_asn1.py [mensajes por proceso] [procesos]
"""
import os
import subprocess
import sys
import tempfile

OBRA = "/opt/oai/cmake_targets/lte_build_oai/build"

PRUEBA = r"""#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "codec_nb.h"

/* Mensajes válidos de partida, los del UE simulado (nb/sim/ue_protocolo.hpp) */
static const char *const CCCH[] = {"222468acf134400000", "20b582468ac2c00000", NULL};
static const char *const DCCH[] = {
  "10000a83a08cbb84044cc0380000000008", "300407560809990700000000", "0000", "0600", "1800", "80", "78", "2800", "2000",
  "10100399c9c0001690203a0800", "3800", "0800", "10fc", NULL};

static unsigned semilla;
static int azar(int n) { return rand_r(&semilla) % n; }

static int hex(const char *h, unsigned char *b)
{
  int n = 0;
  for (; h[2 * n]; n++) { unsigned v; sscanf(h + 2 * n, "%2x", &v); b[n] = (unsigned char)v; }
  return n;
}

int main(int argc, char **argv)
{
  long total = atol(argv[1]), ok[2] = {0, 0}, no_vuelve = 0;
  static volatile unsigned suma;
  semilla = (unsigned)atoi(argv[2]);
  static unsigned char b[2000], otra[20000];
  /* Los avisos que manda el eNB (Paging-NB), hechos a mano bit a bit; llenos caben en un bloque de 680 bits */
  static const nb_mac_aviso_t quien[16] = {{1, 1, 0xc00000ad}, {2, 0x5a, 0xffffffff}};
  if (nb_codec_aviso(otra, 85, quien, 1) != 7 || memcmp(otra, b, hex("40001c00000ad0", b)) ||
      nb_codec_aviso(otra, 85, quien, 2) != 12 || memcmp(otra, b, hex("40801c00000ad0b5fffffffe", b)) ||
      nb_codec_aviso(otra, 85, quien, 15) != 82 || nb_codec_aviso(otra, 85, quien, 16) != 0 || nb_codec_aviso(otra, 85, quien, 17) != 0)
    return printf("Paging-NB mal codificado\n"), 1;
  for (long i = 0; i < total; i++) {
    const int dcch = i & 1;
    const char *const *base = dcch ? DCCH : CCCH;
    int cuantos = 0, n;
    while (base[cuantos]) cuantos++;
    memset(b, 0, sizeof(b));
    if (azar(4) == 0) {
      n = 1 + azar(azar(8) ? 40 : 1600);
      for (int k = 0; k < n; k++) b[k] = (unsigned char)azar(256);
    } else {
      n = hex(base[azar(cuantos)], b);
      if (azar(3) == 0) for (int extra = azar(200); extra > 0; extra--) b[n++] = (unsigned char)azar(256);
      for (int c = azar(6); c > 0; c--) b[azar(n)] ^= (unsigned char)(1 << azar(8));
      if (azar(4) == 0) n = 1 + azar(n);
    }
    unsigned char *p = malloc((size_t)n);
    memcpy(p, b, (size_t)n);
    if (dcch) {
      nb_rrc_ul_t m;
      void *asn;
      if (nb_codec_ul_dcch(p, (size_t)n, &m, &asn) == 0) {
        ok[1]++;
        /* todo lo que señala tiene que poder leerse: lo comprueba AddressSanitizer */
        for (unsigned k = 0; k < m.nas.n; k++) suma += m.nas.p[k];
        if (m.nas.n) {
          const size_t largo = nb_codec_dl_nas(otra, sizeof(otra), (unsigned char)(i % 3), m.nas);
          if (!largo) no_vuelve++;
        }
        if (m.mme.mnc_cifras > 3 || m.mme.mcc > 999 || m.mme.mnc > 999) return printf("PLMN imposible\n"), 1;
      }
      nb_codec_soltar(asn);
    } else {
      nb_rrc_identidad_t id;
      unsigned char causa;
      if (nb_codec_msg3(p, (size_t)n, &id, &causa) == 0) {
        ok[0]++;
        if (causa > 7 || id.aleatoria >> 40) return printf("causa %d o identidad fuera de margen\n", causa), 1;
      }
    }
    free(p);
  }
  printf("semilla %s: %ld mensajes; buenos: %ld UL-CCCH-NB y %ld UL-DCCH-NB; %ld NAS no se vuelven a codificar\n", argv[2], total, ok[0],
         ok[1], no_vuelve);
  return ok[0] < 100 || ok[1] < 100;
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
                        "-I/opt/oai/openair2/RRC/NB", "-I/opt/nb/rrc", "-I/opt/nb/mac", "-I/opt/oai/common/utils", "-I%s/CMakeFiles/Rel14" % OBRA, fuente,
                        "/opt/oai/common/utils/nb_ajustes.c",
                        "%s/libRRC_LIB.a" % OBRA, "-lm", "-o", binario], check=True)
        entorno = dict(os.environ, ASAN_OPTIONS="detect_leaks=1:allocator_may_return_null=1")
        hijos = [subprocess.Popen([binario, total, str(s)], env=entorno) for s in range(1, procesos + 1)]
        return max([abs(h.wait()) for h in hijos])


if __name__ == "__main__":
    sys.exit(main())
