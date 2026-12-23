/* nextGeNBIot: el detector NPRACH y la redemodulación del Msg3 actuales frente a los que salieron al aire
 * (referencia/, 8bb4c94). Mismas entradas, y los resultados tienen que ser iguales bit a bit, también los
 * intermedios en coma flotante. Lo compila y ejecuta exactitud.py; sale con 1 si algo difiere. */
#include <assert.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define TOTAL 76800
typedef struct {
  struct { int samples_per_tti; } frame_parms;
  struct { int32_t ***rxdata; } common_vars;
} PHY_VARS_eNB;
static struct { double ul_cfo; } ajustes;
#define nb_ajustes() (&ajustes)

#define printf(...) ((void)0)
#include "nprach_actual.inc"
#undef printf
#include "nprach_8bb4c94.c"
#include "redemod_actual.inc"
#include "escala_actual.inc"
/* la referencia guarda la CFO en una variable estática la primera vez: se compara con CFO 0 (campo) y, en un segundo
 * ejecutable, con otra (-DCFO=...) */
#include "ul_redemod_8bb4c94.c"
#ifndef CFO
#define CFO 0
#endif

static int32_t trama[TOTAL];
static uint64_t semilla = 88172645463325252ULL;
static uint32_t azar(void) { semilla ^= semilla << 13; semilla ^= semilla >> 7; semilla ^= semilla << 17; return (uint32_t)(semilla >> 16); }
static double uniforme(void) { return azar() / 4294967296.0; }
static double normal(void) { return sqrt(-2 * log(uniforme() + 1e-12)) * cos(2 * M_PI * uniforme()); }
/* El ruido sale de una reserva de muestras gaussianas leída desde un punto al azar: generarlo cada vez era casi todo el tiempo */
#define RESERVA (1 << 19)
static double reserva[RESERVA];
static int cursor;
static double ruido_gauss(void) { cursor = (cursor + 1) & (RESERVA - 1); return reserva[cursor]; }
static int16_t sat(double x) { return (int16_t)(x > 32767 ? 32767 : x < -32768 ? -32768 : lrint(x)); }

/* Suma un preámbulo de formato 0 (4 grupos, CP 2048/4, símbolos de 2048 muestras a 7,68 MHz) */
static void preambulo(int tti, double amplitud, int n0, int sc_offset, int inicio, double cfo, int retardo)
{
  int16_t *iq = (int16_t *)trama;
  int i, g;
  const int base = (n0 / 12) * 12, a0 = n0 % 12, a1 = a0 ^ 1, a2 = a1 < 6 ? a1 + 6 : a1 - 6, a3 = a2 ^ 1;
  const int salto[4] = { a0, a1, a2, a3 };
  const double fase = 2 * M_PI * uniforme();
  for (g = 0; g < 4; g++) {
    const int sc = (sc_offset + base + salto[g]) % 48;
    const double f = (tti == 1920 ? 457.5e3 : 1807.5e3) + (sc - 24 + 0.5) * 3750 + cfo;
    for (i = 0; i < (336 * tti / 240); i++) {
      const long t = retardo + (long)g * (336 * tti / 240) + i, n = (inicio + t) % (10 * tti);
      const double ph = fase + 2 * M_PI * f * t / (tti * 1000.0);
      iq[2 * n]     = sat(iq[2 * n] + amplitud * cos(ph));
      iq[2 * n + 1] = sat(iq[2 * n + 1] + amplitud * sin(ph));
    }
  }
}

/* Ruido gaussiano y, si n0 >= 0, un preámbulo */
static void generar(int tti, double ruido, double amplitud, int n0, int sc_offset, int inicio, double cfo, int retardo)
{
  int16_t *iq = (int16_t *)trama;
  cursor = azar() & (RESERVA - 1);
  for (int i = 0; i < 20 * tti; i++) iq[i] = sat(ruido * ruido_gauss());
  if (n0 >= 0) preambulo(tti, amplitud, n0, sc_offset, inicio, cfo, retardo);
}

static double ahora(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1e6 + t.tv_nsec / 1e3; }
static int cmp(const void *a, const void *b) { const double d = *(const double *)a - *(const double *)b; return (d > 0) - (d < 0); }
static double mediana(double *v, int n) { qsort(v, n, sizeof *v, cmp); return v[n / 2]; }

#define CASOS 480
static double t_ref[CASOS], t_act[CASOS];

static void probar_tasas(void)
{
  int32_t *antena[1] = { trama }, **celda[1] = { antena };
  PHY_VARS_eNB eNB = { { 0 }, { celda } };
  nbiot_nprach_period_ms = 40;
  nbiot_nprach_num_sc = 48;
  nbiot_nprach_sc_offset = 0;
  for (int caso = 0; caso < 480; caso++) {
    const int ini = caso % 10, fin = (ini + 5) % 10240;
    const int n0 = caso < 240 ? caso % 48 : -1;
    nbiot_nprach_start_ms = ini;
    for (int tti = 1920; tti <= 7680; tti *= 4) {
      uint16_t r = 0, p = 99, a = 99;
      eNB.frame_parms.samples_per_tti = tti;
      generar(tti, 40, 20, n0, 0, ini * tti, (caso % 5 - 2) * 90, (caso % 100) * (tti / 1920));
      int d = process_nprach_NB_IoT(&eNB, fin / 10, fin % 10, &r, &p, &a);
      assert(d == (n0 >= 0));
      if (d) assert(p == n0 && r == 1 && a == 0);
    }
  }
  puts("NPRACH a 1,92 y 7,68 MS/s: por tasa 240 aciertos y 0 falsas alarmas en 240 ventanas de ruido");
}

/* Varios módems en la misma ventana, con preámbulos, niveles (hasta 3 dB entre ellos), desvíos y retardos distintos: ni uno
 * de más, y casi todos los que hay */
static void probar_varios(void)
{
  int32_t *antena[1] = { trama }, **celda[1] = { antena };
  PHY_VARS_eNB eNB = { { 7680 }, { celda } };
  int hay = 0, vistos = 0, inventados = 0;
  nbiot_nprach_period_ms = 40;
  nbiot_nprach_num_sc = 12;
  nbiot_nprach_sc_offset = 0;
  for (int caso = 0; caso < 600; caso++) {
    const int ini = caso % 10, fin = ini + 5, n = 2 + caso % 3;
    uint16_t r[4] = {0}, p[4] = {0}, a[4] = {0};
    int puestos = 0;
    nbiot_nprach_start_ms = ini;
    generar(7680, 40, 0, -1, 0, 0, 0, 0);
    for (int i = 0; i < n; i++) {
      int n0;
      do n0 = azar() % 12; while (puestos >> n0 & 1);
      puestos |= 1 << n0;
      preambulo(7680, 400 * (1 + .41 * uniforme()), n0, 0, ini * 7680, (uniforme() - .5) * 400, azar() % 200);
    }
    const int d = process_nprach_NB_IoT(&eNB, fin / 10, fin % 10, r, p, a);
    hay += n;
    for (int i = 0; i < d; i++) {
      if (puestos >> p[i] & 1) { vistos++; puestos &= ~(1 << p[i]); }
      else inventados++;
    }
  }
  printf("NPRACH con 2 a 4 preámbulos a la vez: %d de %d detectados, %d inventados\n", vistos, hay, inventados);
  if (inventados || vistos < hay * 98 / 100) exit(1);
}

static void probar_nprach(void)
{
  int32_t *antena[1] = { trama }, **celda[1] = { antena };
  PHY_VARS_eNB eNB = { { 7680 }, { celda } };
  static const int grupos[4] = { 12, 24, 36, 48 };
  int caso, malos = 0, detectados = 0, con_preambulo = 0, acertados = 0;

  for (caso = 0; caso < CASOS; caso++) {
    const int tipo = caso % 6, num_sc = grupos[azar() % 4], offset = (azar() % 4) * 12;
    const int fin = (int)(azar() % 10240), ini = (fin + 10240 - 5) % 10240;
    const int n0 = tipo < 2 ? -1 : (int)(azar() % num_sc);
    static const double ruidos[6] = { 1, 3000, 1, 40, 300, 20000 }, amplitudes[6] = { 0, 0, 20, 15, 60, 30000 };
    uint16_t r1[4] = {0}, p1[4] = {0}, a1[4] = {0}, r2[4] = {0}, p2[4] = {0}, a2[4] = {0};
    double p[4][48], suma[NPRACH_MAX], med, t0, t1, t2;
    int lista[NPRACH_MAX];
    uint32_t d1, d2;
    nbiot_nprach_period_ms = 40; nbiot_nprach_start_ms = ini % 40;
    nbiot_nprach_num_sc = num_sc; nbiot_nprach_sc_offset = offset;
    generar(7680, ruidos[tipo], amplitudes[tipo], n0, offset, (ini % 10) * 7680, (uniforme() - .5) * 400, azar() % 400);
    if (caso == 1) memset(trama, 0, sizeof trama);
    t0 = ahora();
    d1 = ref_process_nprach(&eNB, fin / 10, fin % 10, r1, p1, a1);
    t1 = ahora();
    d2 = process_nprach_NB_IoT(&eNB, fin / 10, fin % 10, r2, p2, a2);
    t2 = ahora();
    t_ref[caso] = t1 - t0; t_act[caso] = t2 - t1;
    /* intermedios: mismas funciones que usa process_nprach_NB_IoT */
    { static double yr[NPRACH_LEN], yi[NPRACH_LEN];
      nprach_diezmar((int16_t *)trama, TOTAL, (long)(ini % 10) * 7680, yr, yi);
      nprach_energias(yr, yi, p);
      nprach_decidir(p, offset, num_sc, lista, suma, &med); }
    if (d1 != d2 || memcmp(r1, r2, sizeof r1) || memcmp(p1, p2, sizeof p1) || memcmp(a1, a2, sizeof a1)
        || memcmp(p, ref_energias, sizeof p) || memcmp(&med, &ref_mediana, sizeof med)) {
      if (malos++ < 5) printf("  NPRACH caso %d: distinto (detección %u/%u, preámbulo %u/%u)\n", caso, d1, d2, p1[0], p2[0]);
    }
    detectados += d2; con_preambulo += n0 >= 0; acertados += (n0 >= 0 && d2 && p2[0] == n0);
  }
  printf("NPRACH: %d casos, %d distintos; %d con preámbulo, %d detectados, %d con la subportadora correcta; "
         "mediana %.0f µs antes, %.0f µs ahora\n", CASOS, malos, con_preambulo, detectados, acertados, mediana(t_ref, CASOS), mediana(t_act, CASOS));
  /* que la prueba no sea trivial: tiene que haber detecciones y casos sin detección */
  if (malos || acertados < con_preambulo / 2 || detectados == CASOS) exit(1);
}

static void probar_redemod(void)
{
  static int16_t a[2 * 14 * 512], b[2 * 14 * 512];
  int caso, i, malos = 0, saturados = 0;
  ajustes.ul_cfo = CFO;
  for (caso = 0; caso < CASOS; caso++) {
    static const double niveles[4] = { 2, 200, 3000, 25000 };
    const double nivel = niveles[caso % 4], f = 1807.5e3 + ((int)(azar() % 12) - 5.5) * 15000;
    const int frame = azar() % 1024, sf = azar() % 10;
    double t0, t1, t2;
    cursor = azar() & (RESERVA - 1);
    for (i = sf * 7680; i < (sf + 1) * 7680; i++) {
      ((int16_t *)trama)[2 * i]     = sat(nivel * (cos(2 * M_PI * f * i / 7.68e6) + .5 * ruido_gauss()));
      ((int16_t *)trama)[2 * i + 1] = sat(nivel * (sin(2 * M_PI * f * i / 7.68e6) + .5 * ruido_gauss()));
    }
    memset(a, 0x5a, sizeof a); memset(b, 0x5a, sizeof b);
    t0 = ahora(); ref_ul_redemod((int16_t *)trama, a, frame, sf, 114);
    t1 = ahora(); nb_ul_redemod((int16_t *)trama, b, frame, sf, 114);
    t2 = ahora(); t_ref[caso] = t1 - t0; t_act[caso] = t2 - t1;
    if (memcmp(a, b, sizeof a) && malos++ < 5) printf("  Msg3 caso %d: distinto\n", caso);
    for (i = 0; i < 2 * 14 * 512; i++) saturados += b[i] == 32767 || b[i] == -32767;
  }
  printf("Redemodulación del Msg3 (CFO %g Hz): %d casos, %d distintos, %d valores saturados; "
         "mediana %.0f µs antes, %.0f µs ahora\n", (double)CFO, CASOS, malos, saturados, mediana(t_ref, CASOS), mediana(t_act, CASOS));
  if (malos || !saturados) exit(1);
}

/* Escala digital del transmisor frente al bucle original («short << bits» en I y en Q), con los desplazamientos 0..15 */
static void probar_escala(void)
{
  static int32_t a[7680], b[7680];
  int bits, i, n, casos = 0, malos = 0;
  for (bits = 0; bits < 16; bits++)
    for (n = 7680 - 9; n <= 7680; n++, casos++) {
      for (i = 0; i < 7680; i++) a[i] = b[i] = (int32_t)azar();
      for (i = 0; i < n; i++) {
        ((short *)&a[i])[0] = ((short *)&a[i])[0] << bits;
        ((short *)&a[i])[1] = ((short *)&a[i])[1] << bits;
      }
      nb_escalar_iq(b, n, bits);
      if (memcmp(a, b, sizeof a)) malos++;
    }
  printf("Escala IQ del transmisor: %d casos, %d distintos\n", casos, malos);
  if (malos) exit(1);
}

#ifndef SOLO_REDEMOD
#include "../../openair1/PHY/LTE_TRANSPORT/sc_rotation_NB_IoT.h"

static void probar_rotaciones(void)
{
  /* Huella por valor de las 24 tablas de c0fcf9e, incluidos los ceros finales. */
  uint64_t h = UINT64_C(14695981039346656037);
  for (int tono = 0; tono < 12; tono++) {
    for (int i = 0; i < 120; i++) {
      h = (h ^ (uint16_t)nb_phi_re[tono][i]) * UINT64_C(1099511628211);
      h = (h ^ (uint16_t)nb_phi_im[tono][i]) * UINT64_C(1099511628211);
    }
  }
  assert(h == UINT64_C(0x1821bc2a273fa39d));
}
#endif

int main(void)
{
  int i;
  for (i = 0; i < RESERVA; i++) reserva[i] = normal();
#ifndef SOLO_REDEMOD
  probar_rotaciones();
  probar_nprach();
  probar_varios();
  probar_tasas();
  probar_escala();
#endif
  probar_redemod();
  return 0;
}
