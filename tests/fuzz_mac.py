#!/usr/bin/env python3
"""Bloques al azar contra el analizador de cabeceras MAC de subida del eNB (O36).

Extrae parse_ulsch_header_NB_IoT() de eNB_scheduler_ulsch_NB_IoT.c, la compila aparte con AddressSanitizer y UBSan y le
pasa 3 000 000 de bloques de 1 a 130 bytes: no puede salirse del bloque ni de sus tablas, ni dar más de 5 elementos.

Ejecutar desde la raíz del proyecto: python3 tests/fuzz_mac.py
Requiere gcc (Linux).
"""
import os
import re
import subprocess
import sys
import tempfile

RAIZ = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
MAC = os.path.join(RAIZ, "enb", "openair2", "LAYER2", "MAC")

PRUEBA = r"""#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define LOG_W(...)
%s
%s
%s
int main(void)
{
  unsigned semilla = 1;
  long ok = 0, vacios = 0;
  for (long n = 0; n < 3000000; n++) {
    int tb = 1 + rand_r(&semilla) %% 130;
    uint8_t *p = malloc(tb);
    int sesgo = rand_r(&semilla) %% 3;
    for (int i = 0; i < tb; i++) {
      p[i] = rand_r(&semilla);
      if (sesgo == 1) p[i] |= 0x20;            /* muchas subcabeceras encadenadas */
      if (sesgo == 2 && i > 2) p[i] &= 0x1f;   /* pocas */
    }
    uint8_t ce = 99, sdu = 99, ces[5], lcids[5];
    uint16_t lon[5];
    uint8_t *q = parse_ulsch_header_NB_IoT(p, &ce, &sdu, ces, lcids, lon, tb);
    if (ce > 5 || sdu > 5) return printf("contadores %%d %%d\n", ce, sdu), 1;
    long usado = q - p;
    for (int i = 0; i < ce; i++)
      usado += ces[i] == LONG_BSR ? 3 : ces[i] == CRNTI ? 2 :
               (ces[i] == POWER_HEADROOM || ces[i] == TRUNCATED_BSR || ces[i] == SHORT_BSR) ? 1 : 0;
    for (int i = 0; i < sdu; i++) usado += lon[i];
    if (usado > tb) return printf("se sale: %%ld > %%d\n", usado, tb), 1;
    if (ce || sdu) ok++; else vacios++;
    free(p);
  }
  printf("3000000 bloques sin salirse: %%ld con contenido, %%ld ignorados o vacios\n", ok, vacios);
  return 0;
}
"""


def leer(nombre):
    with open(os.path.join(MAC, nombre), encoding="latin-1") as f:
        return f.read()


def programa():
    fuente = leer("eNB_scheduler_ulsch_NB_IoT.c")
    funcion = fuente[fuente.index("#define NB_MAX_SUBPDU"):fuente.index("void fill_DCI_N0(")]
    defs = leer("defs_NB_IoT.h")
    estructuras = []
    for nombre in ("SCH_SUBHEADER_FIXED_NB_IoT", "SCH_SUBHEADER_SHORT_NB_IoT", "SCH_SUBHEADER_LONG_NB_IoT"):
        m = (re.search(r"typedef struct \{[^}]*\}\s*__attribute__\(\(__packed__\)\)\s*%s;" % nombre, defs)
             or re.search(r"typedef struct[^{;]*\{[^}]*\}[^;]*\b%s;" % nombre, defs))
        estructuras.append(m.group(0))
    valores = "\n".join(re.findall(
        r"^#define (?:EXTENDED_POWER_HEADROOM|POWER_HEADROOM|CRNTI|TRUNCATED_BSR|SHORT_BSR|LONG_BSR|SHORT_PADDING) \d+",
        defs, re.M))
    return PRUEBA % (valores, "\n".join(estructuras), funcion)


def main():
    with tempfile.TemporaryDirectory() as tmp:
        fuente, binario = os.path.join(tmp, "f.c"), os.path.join(tmp, "f")
        with open(fuente, "w", encoding="latin-1") as f:
            f.write(programa())
        subprocess.run(["gcc", "-std=gnu99", "-O1", "-g", "-fsanitize=address,undefined", "-fno-sanitize-recover=all",
                        "-Wall", fuente, "-o", binario], check=True)
        return subprocess.run([binario]).returncode


if __name__ == "__main__":
    sys.exit(main())
