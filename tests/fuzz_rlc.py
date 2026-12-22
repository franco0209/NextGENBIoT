#!/usr/bin/env python3
"""PDU de RLC AM al azar contra los analizadores de recepción del eNB (O39).

Extrae rlc_am_get_data_pdu_infos(), rlc_am_get_control_pdu_infos() y rlc_am_nack_list_ok(), las compila aparte con
AddressSanitizer y UBSan y les pasa 3 000 000 de PDU de datos y otras tantas de estado, cada una en un búfer de su tamaño
exacto: no pueden leer fuera de ella y, si las dan por buenas, las longitudes y los NACK tienen que ser coherentes.

Ejecutar desde la raíz del proyecto: python3 tests/fuzz_rlc.py [directorio AM_v9.3.0]
Requiere gcc (Linux).
"""
import os
import re
import subprocess
import sys
import tempfile

RAIZ = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
AM = os.path.join(RAIZ, "enb", "openair2", "LAYER2", "RLC", "AM_v9.3.0")

PRUEBA = r"""#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define LOG_D(...)
#define LOG_W(...)
#define LOG_E(...)
#define AssertFatal(c, ...) do { if (!(c)) abort(); } while (0)
typedef int32_t sdu_size_t;
typedef int16_t rlc_sn_t;
typedef int protocol_ctxt_t;
%(constantes)s
%(tipos)s
typedef struct { int channel_id; rlc_sn_t vt_a, vt_s; rlc_am_control_pdu_info_t control_pdu_info; } rlc_am_entity_t;
%(funciones)s

static unsigned semilla = 1;
static int azar(int n) { return rand_r(&semilla) %% n; }
static void bit(uint8_t *p, int *n, unsigned v, int ancho)
{
  for (int i = ancho - 1; i >= 0; i--, (*n)++) p[*n / 8] |= ((v >> i) & 1) << (7 - *n %% 8);
}
static volatile uint8_t sumidero;

/* Cabecera de datos con forma de verdad (LI pequeños o absurdos, datos de sobra o de menos) o bytes sin más */
static int hacer_datos(uint8_t *p)
{
  int n = 0, e = azar(3) != 0, rf = azar(4) == 0;
  if (azar(4) == 0) { int t = 1 + azar(60); for (int i = 0; i < t; i++) p[i] = rand_r(&semilla); p[0] |= 0x80; return t; }
  bit(p, &n, 1, 1); bit(p, &n, rf, 1); bit(p, &n, azar(8), 3); bit(p, &n, e, 1); bit(p, &n, azar(1024), 10);
  if (rf) { bit(p, &n, azar(2), 1); bit(p, &n, azar(8) ? azar(300) : 32000 + azar(768), 15); }
  int suma = 0;
  if (e) {
    int k = azar(20) ? 1 + azar(5) : 100 + azar(60);
    for (int i = 0; i < k; i++) {
      int li = azar(30) == 0 ? azar(2048) : azar(8);
      bit(p, &n, i + 1 < k, 1); bit(p, &n, li, 11); suma += li;
    }
    n = (n + 7) / 8 * 8;
  }
  int datos = azar(3) == 0 ? azar(4) : (suma < 200 ? suma : 200) + azar(12) - 3;
  int t = n / 8 + (datos > 0 ? datos : 0);
  for (int i = n / 8; i < t; i++) p[i] = rand_r(&semilla);
  if (azar(8) == 0) t = 1 + azar(t);                                  /* cortada */
  return t;
}

/* STATUS con forma de verdad, a veces cortado, o bytes sin más */
static int hacer_estado(uint8_t *p, int vt_a)
{
  int n = 0, e1 = azar(3) != 0;
  if (azar(4) == 0) { int t = 1 + azar(60); for (int i = 0; i < t; i++) p[i] = rand_r(&semilla); p[0] &= 0x7f; return t; }
  bit(p, &n, 0, 1); bit(p, &n, azar(10) ? 0 : azar(8), 3); bit(p, &n, (vt_a + azar(9)) %% 1024, 10); bit(p, &n, e1, 1);
  if (e1) {
    int k = azar(50) ? 1 + azar(4) : 200 + azar(900), sn = (vt_a + azar(3) + (azar(20) ? 0 : azar(1024))) %% 1024;
    for (int i = 0; i < k; i++) {
      int e2 = azar(3) == 0;
      bit(p, &n, sn, 10); bit(p, &n, i + 1 < k, 1); bit(p, &n, e2, 1);
      if (e2) { int a = azar(200); bit(p, &n, a, 15); bit(p, &n, azar(8) ? a + azar(30) : azar(32768), 15); }
      if (azar(3)) sn = (sn + 1) %% 1024;
    }
  }
  int t = (n + 7) / 8;
  if (azar(6) == 0) t = 1 + azar(t);
  return t;
}

int main(void)
{
  static uint8_t borrador[8192];
  static rlc_am_entity_t ent;
  protocol_ctxt_t ctxt = 0;
  long datos_ok = 0, estados_ok = 0, listas_ok = 0;
  for (long it = 0; it < 3000000; it++) {
    memset(borrador, 0, sizeof borrador);
    int t = hacer_datos(borrador);
    uint8_t *p = malloc(t);
    memcpy(p, borrador, t);
    rlc_am_pdu_info_t d;
    if (rlc_am_get_data_pdu_infos(&ctxt, &ent, (rlc_am_pdu_sn_10_t *)p, t, &d) >= 0) {
      int suma = 0;
      if (d.payload_size <= 0 || d.header_size + d.payload_size != t || d.payload != p + d.header_size ||
          d.num_li > RLC_AM_MAX_SDU_IN_PDU)
        return printf("datos: cabecera %%d y datos %%d en una PDU de %%d\n", d.header_size, d.payload_size, t), 1;
      for (int i = 0; i < d.num_li; i++) {
        if (d.li_list[i] <= 0 || suma + d.li_list[i] > d.payload_size) return printf("datos: LI %%d\n", d.li_list[i]), 1;
        for (int k = 0; k < d.li_list[i]; k++) sumidero += d.payload[suma + k];
        suma += d.li_list[i];
      }
      if (d.hidden_size != d.payload_size - suma) return printf("datos: resto %%d\n", d.hidden_size), 1;
      for (int k = 0; k < d.hidden_size; k++) sumidero += d.payload[suma + k];
      datos_ok++;
    }
    free(p);

    memset(borrador, 0, sizeof borrador);
    ent.vt_a = azar(1024);
    ent.vt_s = (ent.vt_a + azar(8)) %% 1024;
    t = hacer_estado(borrador, ent.vt_a);
    p = malloc(t);
    memcpy(p, borrador, t);
    sdu_size_t queda = t;
    if (rlc_am_get_control_pdu_infos((rlc_am_pdu_sn_10_t *)p, &queda, &ent.control_pdu_info) >= 0) {
      if (queda < 0 || queda > t || ent.control_pdu_info.num_nack > RLC_AM_MAX_NACK_IN_STATUS_PDU)
        return printf("estado: sobran %%d de %%d\n", queda, t), 1;
      estados_ok++;
%(lista)s
    }
    free(p);
  }
  printf("3000000 PDU de datos y 3000000 de estado sin salirse; buenas: %%ld de datos, %%ld de estado, %%ld listas de NACK\n",
         datos_ok, estados_ok, listas_ok);
  return 0;
}
"""

LISTA = r"""      if (ent.control_pdu_info.num_nack && rlc_am_nack_list_ok(&ent)) {
        int antes = 0, en_vuelo = RLC_AM_DIFF_SN(ent.vt_s, ent.vt_a);
        for (int i = 0; i < ent.control_pdu_info.num_nack; i++) {
          int k = RLC_AM_DIFF_SN(ent.control_pdu_info.nack_list[i].nack_sn, ent.vt_a);
          if (k >= en_vuelo || k < antes || ent.control_pdu_info.nack_list[i].so_start > ent.control_pdu_info.nack_list[i].so_end)
            return printf("lista de NACK aceptada con SN %d fuera de sitio\n", k), 1;
          antes = k;
        }
        listas_ok++;
      }"""


def funcion(fuente, nombre):
    """La definición de nombre(), desde la línea del tipo devuelto hasta su llave de cierre."""
    m = re.search(r"^[\w \t\*]*\n?[\w \t\*]*\b%s ?\((?:[^;{]|\n)*?\)\s*\{.*?^\}" % nombre, fuente, re.M | re.S)
    return m.group(0) if m else ""


def main():
    carpeta = sys.argv[1] if len(sys.argv) > 1 else AM

    def leer(nombre):
        with open(os.path.join(carpeta, nombre), encoding="latin-1") as f:
            return f.read().replace("\r\n", "\n")

    constantes = leer("rlc_am_constants.h")
    definiciones = "\n".join(re.findall(
        r"^\s*#\s*define\s+(?:RLC_AM_SN_MODULO|RLC_AM_SN_MASK|RLC_AM_MAX_SDU_IN_PDU|RLC_AM_MAX_NACK_IN_STATUS_PDU|"
        r"RLC_DIFF_SN|RLC_AM_DIFF_SN)\b.*$", constantes, re.M))
    estructuras = leer("rlc_am_structs.h")
    tipos = []
    for nombre in ("nack_sn", "rlc_am_control_pdu_info", "rlc_am_e_li", "rlc_am_pdu_sn_10", "rlc_am_pdu_info"):
        m = re.search(r"typedef struct %s\s*\{.*?\}[^;{}]*;" % nombre, estructuras, re.S)
        if m:
            tipos.append(m.group(0))
    if not any("rlc_am_control_pdu_info_t" in t for t in tipos):
        sys.exit("no encuentro las estructuras de RLC AM")
    estado = leer("rlc_am_status_report.c")
    funciones = [funcion(leer("rlc_am_receiver.c"), "rlc_am_get_data_pdu_infos"),
                 funcion(estado, "rlc_am_read_bit_field"), funcion(estado, "rlc_am_get_control_pdu_infos"),
                 funcion(estado, "rlc_am_nack_list_ok")]
    if not all(funciones[:3]):
        sys.exit("no encuentro los analizadores de RLC AM")
    programa = PRUEBA % {"constantes": definiciones, "tipos": "\n".join(tipos), "funciones": "\n".join(funciones),
                         "lista": LISTA if funciones[3] else ""}
    with tempfile.TemporaryDirectory() as tmp:
        fuente, binario = os.path.join(tmp, "f.c"), os.path.join(tmp, "f")
        with open(fuente, "w", encoding="latin-1") as f:
            f.write(programa)
        subprocess.run(["gcc", "-std=gnu99", "-O1", "-g", "-fsanitize=address,undefined", "-fno-sanitize-recover=all",
                        fuente, "-o", binario], check=True)
        return subprocess.run([binario]).returncode


if __name__ == "__main__":
    sys.exit(main())
