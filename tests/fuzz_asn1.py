#!/usr/bin/env python3
"""Mensajes al azar contra los decodificadores ASN.1 de lo que manda el módem (UL-CCCH-NB y UL-DCCH-NB).

Usa el código generado que lleva la imagen de docker/asan, compilado con AddressSanitizer. Parte de mensajes válidos con
bits cambiados, cortados o alargados, y de bytes al azar; cada uno en un búfer de su tamaño exacto. Se decodifica y se
libera siempre, como hace RRC, y no puede haber accesos fuera de sitio ni fugas (O44). Cuenta además cuántos de los que da por
buenos no se pueden volver a codificar; es informativo.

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
#include "ccch_nb.h"
#include "UL-DCCH-Message-NB.h"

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
  semilla = (unsigned)atoi(argv[2]);
  static unsigned char b[2000], otra[20000];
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
      UL_DCCH_Message_NB_t *m = NULL;
      asn_dec_rval_t r = uper_decode(NULL, &asn_DEF_UL_DCCH_Message_NB, (void **)&m, p, (size_t)n, 0, 0);
      if (r.code == RC_OK) {
        ok[1]++;
        if (uper_encode_to_buffer(&asn_DEF_UL_DCCH_Message_NB, m, otra, sizeof(otra)).encoded < 0) no_vuelve++;
      }
      ASN_STRUCT_FREE(asn_DEF_UL_DCCH_Message_NB, m);
    } else {
      UL_CCCH_Message_NB_t *m = nb_decode_msg3(p, (size_t)n);
      if (m) {
        ok[0]++;
        const RRCConnectionRequest_NB_r13_IEs_t *q =
            &m->message.choice.c1.choice.rrcConnectionRequest_r13.criticalExtensions.choice.rrcConnectionRequest_r13;
        if (q->ue_Identity_r13.present == InitialUE_Identity_PR_randomValue && q->ue_Identity_r13.choice.randomValue.size != 5)
          return printf("identidad aleatoria de %d bytes\n", (int)q->ue_Identity_r13.choice.randomValue.size), 1;
        if (q->establishmentCause_r13 < 0 || q->establishmentCause_r13 > 7) return printf("causa %ld\n", q->establishmentCause_r13), 1;
        ASN_STRUCT_FREE(asn_DEF_UL_CCCH_Message_NB, m);
      }
    }
    free(p);
  }
  printf("semilla %s: %ld mensajes; buenos: %ld UL-CCCH-NB y %ld UL-DCCH-NB; %ld no se vuelven a codificar\n", argv[2], total, ok[0],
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
                        "-I/opt/oai/openair2/RRC/LITE", "-I%s/CMakeFiles/Rel14" % OBRA, fuente,
                        "%s/libRRC_LIB.a" % OBRA, "-lm", "-o", binario], check=True)
        entorno = dict(os.environ, ASAN_OPTIONS="detect_leaks=1:allocator_may_return_null=1")
        hijos = [subprocess.Popen([binario, total, str(s)], env=entorno) for s in range(1, procesos + 1)]
        return max([abs(h.wait()) for h in hijos])


if __name__ == "__main__":
    sys.exit(main())
