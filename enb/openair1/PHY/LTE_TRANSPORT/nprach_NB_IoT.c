/* Modified for Narrowcast-NB (2026-12): preamble detector by correlation. */
/* Modificado para nextGeNBIot (2026-12): el mismo detector, bit a bit, dentro del milisegundo de la subtrama. Fuera
 * el detector anterior de OAI, que nada usaba, y sus tablas. */
/*
 * Licensed to the OpenAirInterface (OAI) Software Alliance under one or more
 * contributor license agreements.  See the NOTICE file distributed with
 * this work for additional information regarding copyright ownership.
 * The OpenAirInterface Software Alliance licenses this file to You under
 * the OAI Public License, Version 1.0  (the "License"); you may not use this file
 * except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *      http://www.openairinterface.org/?page_id=698
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 *-------------------------------------------------------------------------------
 * For more information about the OpenAirInterface (OAI) Software Alliance:
 *      contact@openairinterface.org
 */
/*! \file PHY/LTE_TRANSPORT/nprach_NB_IoT.c
 * \brief Detección del preámbulo NPRACH. No estima el avance temporal.
 */
#include <immintrin.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include "PHY/defs_NB_IoT.h"

/* NB_NPRACH_BEGIN  (tests/narrowcast/exactitud.py compila este bloque y lo compara con la versión de campo) */
/* Narrowcast-NB: preamble detector (TS 36.211 10.1.6, format 0, first repetition).
 * The NB-IoT uplink carrier (anchor PRB) is brought to 240 kHz through a low-pass
 * filter; for every candidate starting subcarrier the energy at the four hopping
 * frequencies is compared with the median over the 48 subcarriers, so the decision
 * does not depend on the receive level. Timing advance is not estimated.
 *
 * nextGeNBIot: corre en el hilo de radio al acabar cada ventana NPRACH, haya preámbulo o no, y tiene que caber en
 * la subtrama (1 ms). La versión de campo no cabía: 1,5 ms con un i5-7440HQ a 3,8 GHz y más de 5 ms si el equipo
 * baja la frecuencia entre subtramas. Esta tarda unas 7 veces menos (tests/narrowcast/exactitud.py mide las dos).
 * Aquí se hacen las MISMAS operaciones en doble precisión y en el mismo orden para cada salida, así que el
 * resultado es idéntico bit a bit. Lo que cambia:
 *   - cada muestra se mezcla una vez por bloque, no en cada una de las ~8 salidas del filtro que la usan;
 *   - las muestras se guardan por fase de diezmado (polifásico): para cada coeficiente, las salidas k..k+15 leen
 *     posiciones contiguas y se calculan a la vez con AVX;
 *   - los cuatro grupos del preámbulo se correlan a la vez.
 * No reordenar las sumas ni usar FMA: cambiaría el redondeo. */
#define NPRACH_DEC    32          /* 7.68 Msps -> 240 kHz */
#define NPRACH_TAPS   257
#define NPRACH_GROUP  336         /* CP 16 + 5 symbols of 64 samples */
#define NPRACH_LEN    (4 * NPRACH_GROUP)
#define NPRACH_SUM_TH   32.0      /* sum of 4 groups / median */
#define NPRACH_GROUP_TH  4.0      /* every group / median */
#define NPRACH_PEAK_TH   0.25     /* every group / strongest NPRACH subcarrier of that group */

#define NPRACH_BLOQUE 112         /* salidas por bloque (12 bloques): las muestras mezcladas caben en la L2 */
#define NPRACH_FILAS  (NPRACH_BLOQUE + (NPRACH_TAPS - 1) / NPRACH_DEC)

static double nprach_taps[NPRACH_TAPS];
/* exp(-j 2 pi 1807.5 kHz t) en la muestra n mod 1024 (1807.5 kHz = 241/1024 of 7.68 MHz); la cola permite leer 32 seguidas */
static double nprach_mix_re[1024 + NPRACH_DEC], nprach_mix_im[1024 + NPRACH_DEC];
static double nprach_rot_re[128], nprach_rot_im[128];

static void nprach_tablas(int reducido)
{
  static int anterior = -1;
  const int taps = 8 * (reducido ? 8 : NPRACH_DEC) + 1;
  const double tasa = reducido ? 1.92e6 : 7.68e6;
  /* 457,5 kHz = 244/1024 de 1,92 MHz. El periodo real es 256 muestras. */
  const int paso = reducido ? 244 : 241;
  double sum = 0;
  int i;

  if (anterior == reducido) return;

  for (i = 0; i < taps; i++) {               /* windowed sinc, 110 kHz */
    const double x = i - (taps - 1) / 2, w = 0.54 - 0.46 * cos(2 * M_PI * i / (taps - 1));
    const double f = 2 * 110e3 / tasa;
    nprach_taps[i] = w * (x == 0 ? f : sin(M_PI * f * x) / (M_PI * x));
    sum += nprach_taps[i];
  }

  for (i = 0; i < taps; i++) nprach_taps[i] /= sum;

  for (i = 0; i < 1024 + NPRACH_DEC; i++) {
    const int m = (i * paso) % 1024;
    nprach_mix_re[i] = cos(2 * M_PI * m / 1024);
    nprach_mix_im[i] = -sin(2 * M_PI * m / 1024);
  }

  for (i = 0; i < 128; i++) { nprach_rot_re[i] = cos(2 * M_PI * i / 128); nprach_rot_im[i] = -sin(2 * M_PI * i / 128); }

  anterior = reducido;
}

/* El búfer circular abarca un número entero de periodos de mezcla a ambas tasas. */
static inline __attribute__((always_inline)) void nprach_filtrar(int dec, const int16_t *rx, int total, long inicio, double *y_re, double *y_im)
{
  static double f_re[NPRACH_DEC][NPRACH_FILAS] __attribute__((aligned(32)));
  static double f_im[NPRACH_DEC][NPRACH_FILAS] __attribute__((aligned(32)));
  const __m256i separar = _mm256_setr_epi32(0, 2, 4, 6, 1, 3, 5, 7);   /* I Q I Q ... -> I I I I Q Q Q Q */
  int k0, k, i, r, v;

  for (k0 = 0; k0 < NPRACH_LEN; k0 += NPRACH_BLOQUE) {
    long n = (inicio + (long)k0 * dec - 4 * dec + total) % total;

    for (k = 0; k < NPRACH_FILAS; k++) {            /* dec muestras seguidas, mezcladas a banda base */
      const double *mix_re = &nprach_mix_re[n % 1024], *mix_im = &nprach_mix_im[n % 1024];
      int16_t iq[2 * NPRACH_DEC];

      for (r = 0; r < dec; r++) {
        iq[2 * r]     = rx[2 * n];
        iq[2 * r + 1] = rx[2 * n + 1];
        if (++n == total) n = 0;
      }

      for (r = 0; r < dec; r += 4) {
        double re[4] __attribute__((aligned(32))), im[4] __attribute__((aligned(32)));
        const __m256i ab = _mm256_permutevar8x32_epi32(
                             _mm256_cvtepi16_epi32(_mm_loadu_si128((const __m128i *)&iq[2 * r])), separar);
        const __m256d a = _mm256_cvtepi32_pd(_mm256_castsi256_si128(ab));
        const __m256d b = _mm256_cvtepi32_pd(_mm256_extracti128_si256(ab, 1));
        const __m256d mr = _mm256_loadu_pd(mix_re + r), mi = _mm256_loadu_pd(mix_im + r);
        _mm256_store_pd(re, _mm256_sub_pd(_mm256_mul_pd(a, mr), _mm256_mul_pd(b, mi)));
        _mm256_store_pd(im, _mm256_add_pd(_mm256_mul_pd(a, mi), _mm256_mul_pd(b, mr)));

        for (v = 0; v < 4; v++) { f_re[r + v][k] = re[v]; f_im[r + v][k] = im[v]; }
      }
    }

    for (k = 0; k < NPRACH_BLOQUE; k += 16) {       /* 16 salidas a la vez; cada una suma sus términos en orden */
      __m256d re[4], im[4];

      for (v = 0; v < 4; v++) re[v] = im[v] = _mm256_setzero_pd();

      for (i = 0; i < (8 * dec + 1); i++) {
        const __m256d t = _mm256_broadcast_sd(&nprach_taps[i]);
        const double *pr = &f_re[i % dec][k + i / dec], *pi = &f_im[i % dec][k + i / dec];
        re[0] = _mm256_add_pd(re[0], _mm256_mul_pd(t, _mm256_loadu_pd(pr)));
        re[1] = _mm256_add_pd(re[1], _mm256_mul_pd(t, _mm256_loadu_pd(pr + 4)));
        re[2] = _mm256_add_pd(re[2], _mm256_mul_pd(t, _mm256_loadu_pd(pr + 8)));
        re[3] = _mm256_add_pd(re[3], _mm256_mul_pd(t, _mm256_loadu_pd(pr + 12)));
        im[0] = _mm256_add_pd(im[0], _mm256_mul_pd(t, _mm256_loadu_pd(pi)));
        im[1] = _mm256_add_pd(im[1], _mm256_mul_pd(t, _mm256_loadu_pd(pi + 4)));
        im[2] = _mm256_add_pd(im[2], _mm256_mul_pd(t, _mm256_loadu_pd(pi + 8)));
        im[3] = _mm256_add_pd(im[3], _mm256_mul_pd(t, _mm256_loadu_pd(pi + 12)));
      }

      for (v = 0; v < 4; v++) {
        _mm256_storeu_pd(&y_re[k0 + k + 4 * v], re[v]);
        _mm256_storeu_pd(&y_im[k0 + k + 4 * v], im[v]);
      }
    }
  }
}

static void nprach_diezmar(const int16_t *rx, int total, long inicio, double *yr, double *yi)
{
  /* Ambas tasas conservan ocho periodos de salida de filtro y 240 kHz de salida.
   * Las llamadas con factor constante evitan divisiones en el bucle de AVX. */
  if (total == 19200) nprach_filtrar(8, rx, total, inicio, yr, yi);
  else nprach_filtrar(NPRACH_DEC, rx, total, inicio, yr, yi);
}

/* Energía de cada grupo del preámbulo en las 48 subportadoras de 3,75 kHz */
static void nprach_energias(const double *y_re, const double *y_im, double p[4][48])
{
  int sc, k, g;

  for (sc = 0; sc < 48; sc++) {
    const int step = (2 * (sc - 24) + 1 + 128) % 128;   /* (sc - 24 + 1/2) * 3.75 kHz */
    __m256d re = _mm256_setzero_pd(), im = re;
    double e[4] __attribute__((aligned(32)));

    for (k = 16; k < NPRACH_GROUP; k++) {               /* un grupo en cada carril */
      const int ph = (step * (k - 16)) % 128;
      const double *r = &y_re[k], *i = &y_im[k];
      const __m256d a = _mm256_setr_pd(r[0], r[NPRACH_GROUP], r[2 * NPRACH_GROUP], r[3 * NPRACH_GROUP]);
      const __m256d b = _mm256_setr_pd(i[0], i[NPRACH_GROUP], i[2 * NPRACH_GROUP], i[3 * NPRACH_GROUP]);
      const __m256d cr = _mm256_broadcast_sd(&nprach_rot_re[ph]), ci = _mm256_broadcast_sd(&nprach_rot_im[ph]);
      re = _mm256_add_pd(re, _mm256_sub_pd(_mm256_mul_pd(a, cr), _mm256_mul_pd(b, ci)));
      im = _mm256_add_pd(im, _mm256_add_pd(_mm256_mul_pd(a, ci), _mm256_mul_pd(b, cr)));
    }

    _mm256_store_pd(e, _mm256_add_pd(_mm256_mul_pd(re, re), _mm256_mul_pd(im, im)));

    for (g = 0; g < 4; g++) p[g][sc] = e[g];
  }
}

static int nprach_cmp(const void *a, const void *b)
{
  const double d = *(const double *)a - *(const double *)b;
  return (d > 0) - (d < 0);
}

/* Subportadoras iniciales de los preámbulos que superan los umbrales, el más fuerte primero (como mucho NPRACH_MAX), y
 * cuántos son. suma y mediana: para el registro. */
#define NPRACH_MAX 4
static int nprach_decidir(double p[4][48], int sc_offset, int num_sc, int lista[NPRACH_MAX], double suma[NPRACH_MAX], double *mediana)
{
  double sorted[4 * 48], median;
  int g, sc, n0, i, n = 0;

  for (g = 0; g < 4; g++)
    for (sc = 0; sc < 48; sc++) sorted[g * 48 + sc] = p[g][sc];

  qsort(sorted, 4 * 48, sizeof(double), nprach_cmp);
  median = sorted[2 * 48] + 1e-9;

  for (n0 = 0; n0 < num_sc && n0 < 48; n0++) {
    const int base = (n0 / 12) * 12, a0 = n0 % 12;
    const int a1 = (a0 % 2 == 0) ? a0 + 1 : a0 - 1;
    const int a2 = (a1 < 6) ? a1 + 6 : a1 - 6;
    const int a3 = (a2 % 2 == 0) ? a2 + 1 : a2 - 1;
    const int hop[4] = { a0, a1, a2, a3 };
    double sum = 0, low = 1e300;
    int peaks = 1;

    for (g = 0; g < 4; g++) {
      const double v = p[g][(sc_offset + base + hop[g]) % 48];
      sum += v;

      if (v < low) low = v;

      /* a tone or a data transmission elsewhere in the band leaks a little into
       * every bin: a preamble is (nearly) the strongest one at each hop */
      for (sc = 0; sc < num_sc && sc < 48; sc++)
        if (v < NPRACH_PEAK_TH * p[g][(sc_offset + sc) % 48]) peaks = 0;
    }

    if (low <= NPRACH_GROUP_TH * median || sum < NPRACH_SUM_TH * median || !peaks) continue;

    for (i = n; i > 0 && sum > suma[i - 1]; i--)
      if (i < NPRACH_MAX) { suma[i] = suma[i - 1]; lista[i] = lista[i - 1]; }

    if (i < NPRACH_MAX) { suma[i] = sum; lista[i] = n0; }
    if (n < NPRACH_MAX) n++;
  }

  *mediana = median;
  return n;
}
/* NB_NPRACH_END */

/* from SIB2, set by the MAC */
int nbiot_nprach_period_ms = 320;
int nbiot_nprach_start_ms  = 8;
int nbiot_nprach_sc_offset = 0;
int nbiot_nprach_num_sc    = 12;
/* system frame number in which the detected preamble started (for RA-RNTI) */
int nbiot_nprach_sfn       = -1;

/* nextGeNBIot: tonos de 15 kHz que ocupa el NPRACH (cuatro subportadoras de 3,75 kHz cada uno) */
int nb_tono_en_nprach(int tono)
{
  return 4 * tono < nbiot_nprach_sc_offset + nbiot_nprach_num_sc && 4 * tono + 4 > nbiot_nprach_sc_offset;
}

/* Tono para enviar datos mientras dura el NPRACH: el libre mas alejado, para que los datos de un modem no tapen el
 * preambulo de otro (tests/narrowcast/nprach_vecino.py). -1 si no hay ninguno */
int nb_tono_fuera_nprach(void)
{
  int mejor = -1, distancia = 0;
  for (int t = 0; t < 12; t++) {
    int d = 0;
    while (d < 12 && !(t - d >= 0 && nb_tono_en_nprach(t - d)) && !(t + d < 12 && nb_tono_en_nprach(t + d))) d++;
    if (d > distancia) { distancia = d; mejor = t; }
  }
  return mejor;
}

/* Cuántos preámbulos hay en la ventana que acaba en esta subtrama; en los vectores, cada uno (sitio para NPRACH_MAX) */
uint32_t process_nprach_NB_IoT(PHY_VARS_eNB *eNB, int frame, uint8_t subframe, uint16_t *rnti, uint16_t *preamble_index, uint16_t *timing_advance)
{
  static double y_re[NPRACH_LEN], y_im[NPRACH_LEN];
  double p[4][48], suma[NPRACH_MAX], median;
  int lista[NPRACH_MAX];
  const int tti   = eNB->frame_parms.samples_per_tti;
  const int start = (frame * 10 + subframe + 10240 - 5) % 10240;      /* the preamble lasts 5.6 ms */
  int n, i;

  if ((tti != 7680 && tti != 1920) || start % nbiot_nprach_period_ms != nbiot_nprach_start_ms % nbiot_nprach_period_ms)
    return 0;

  nprach_tablas(tti == 1920);
  nprach_diezmar((const int16_t *)&eNB->common_vars.rxdata[0][0][0], 10 * tti, (long)(start % 10) * tti, y_re, y_im);
  nprach_energias(y_re, y_im, p);
  n = nprach_decidir(p, nbiot_nprach_sc_offset, nbiot_nprach_num_sc, lista, suma, &median);

  if (!n) return 0;

  nbiot_nprach_sfn = start / 10;
  printf("\ndetection !!!   at frame %i \n", nbiot_nprach_sfn);
  for (i = 0; i < n; i++) {
    preamble_index[i] = lista[i];
    timing_advance[i] = 0;
    rnti[i]           = 1 + nbiot_nprach_sfn / 4;
    printf("estimated subaccier = %i (metric/median = %.0f)\n", lista[i], suma[i] / median);
  }
  return n;
}
