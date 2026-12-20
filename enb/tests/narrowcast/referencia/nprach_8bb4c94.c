/* REFERENCIA de las pruebas, no se compila en el eNB: detector NPRACH tal como salió al aire el 16-12-2026
 * (8bb4c94), sin los printf. tests/narrowcast/exactitud.py exige que el actual dé los mismos números, bit a bit. */
/* Narrowcast-NB: preamble detector (TS 36.211 10.1.6, format 0, first repetition).
 * The NB-IoT uplink carrier (anchor PRB) is brought to 240 kHz through a low-pass
 * filter; for every candidate starting subcarrier the energy at the four hopping
 * frequencies is compared with the median over the 48 subcarriers, so the decision
 * does not depend on the receive level. Timing advance is not estimated. */
#define REF_NPRACH_DEC    32          /* 7.68 Msps -> 240 kHz */
#define REF_NPRACH_TAPS   257
#define REF_NPRACH_GROUP  336         /* CP 16 + 5 symbols of 64 samples */
#define REF_NPRACH_LEN    (4 * REF_NPRACH_GROUP)
#define REF_NPRACH_SUM_TH   32.0      /* sum of 4 groups / median */
#define REF_NPRACH_GROUP_TH  4.0      /* every group / median */
#define REF_NPRACH_PEAK_TH   0.25     /* every group / strongest NPRACH subcarrier of that group */

static double ref_energias[4][48], ref_mediana;

static int ref_nprach_cmp(const void *a, const void *b)
{
  const double d = *(const double *)a - *(const double *)b;
  return (d > 0) - (d < 0);
}

uint32_t ref_process_nprach(PHY_VARS_eNB *eNB, int frame, uint8_t subframe, uint16_t *rnti, uint16_t *preamble_index, uint16_t *timing_advance)
{
  static double taps[REF_NPRACH_TAPS], mix_re[1024], mix_im[1024], rot_re[128], rot_im[128];
  static int ready = 0;
  const int tti   = eNB->frame_parms.samples_per_tti;
  const int total = 10 * tti;
  const int now   = frame * 10 + subframe;
  const int start = (now + 10240 - 5) % 10240;      /* the preamble lasts 5.6 ms */
  const int16_t *rx;
  double y_re[REF_NPRACH_LEN], y_im[REF_NPRACH_LEN], p[4][48], sorted[4 * 48], median, best = 0;
  int i, k, g, sc, n0, best_n0 = -1;

  if (tti != 7680 || start % nbiot_nprach_period_ms != nbiot_nprach_start_ms % nbiot_nprach_period_ms)
    return 0;

  if (!ready) {
    double sum = 0;

    for (i = 0; i < REF_NPRACH_TAPS; i++) {             /* windowed sinc, 110 kHz */
      const double x = i - (REF_NPRACH_TAPS - 1) / 2, w = 0.54 - 0.46 * cos(2 * M_PI * i / (REF_NPRACH_TAPS - 1));
      const double f = 2 * 110e3 / 7.68e6;
      taps[i] = w * (x == 0 ? f : sin(M_PI * f * x) / (M_PI * x));
      sum += taps[i];
    }

    for (i = 0; i < REF_NPRACH_TAPS; i++) taps[i] /= sum;

    for (i = 0; i < 1024; i++) { mix_re[i] = cos(2 * M_PI * i / 1024); mix_im[i] = -sin(2 * M_PI * i / 1024); }

    for (i = 0; i < 128; i++) { rot_re[i] = cos(2 * M_PI * i / 128); rot_im[i] = -sin(2 * M_PI * i / 128); }

    ready = 1;
  }

  rx = (const int16_t *)&eNB->common_vars.rxdata[0][0][0];   /* circular, one frame */

  for (k = 0; k < REF_NPRACH_LEN; k++) {
    const long centre = (long)(start % 10) * tti + (long)k * REF_NPRACH_DEC;
    double re = 0, im = 0;

    for (i = 0; i < REF_NPRACH_TAPS; i++) {
      const long n = (centre + i - (REF_NPRACH_TAPS - 1) / 2 + total) % total;
      const int m = (int)((n * 241) % 1024);        /* 1807.5 kHz = 241/1024 of 7.68 MHz */
      const double a = rx[2 * n], b = rx[2 * n + 1];
      re += taps[i] * (a * mix_re[m] - b * mix_im[m]);
      im += taps[i] * (a * mix_im[m] + b * mix_re[m]);
    }

    y_re[k] = re;
    y_im[k] = im;
  }

  for (g = 0; g < 4; g++) {
    for (sc = 0; sc < 48; sc++) {
      const int step = (2 * (sc - 24) + 1 + 128) % 128;   /* (sc - 24 + 1/2) * 3.75 kHz */
      double re = 0, im = 0;

      for (k = 16; k < REF_NPRACH_GROUP; k++) {
        const int ph = (step * (k - 16)) % 128;
        const double a = y_re[g * REF_NPRACH_GROUP + k], b = y_im[g * REF_NPRACH_GROUP + k];
        re += a * rot_re[ph] - b * rot_im[ph];
        im += a * rot_im[ph] + b * rot_re[ph];
      }

      p[g][sc] = re * re + im * im;
      sorted[g * 48 + sc] = p[g][sc];
    }
  }

  memcpy(ref_energias, p, sizeof p);   /* solo para la prueba */
  qsort(sorted, 4 * 48, sizeof(double), ref_nprach_cmp);
  median = sorted[2 * 48] + 1e-9;
  ref_mediana = median;

  for (n0 = 0; n0 < nbiot_nprach_num_sc && n0 < 48; n0++) {
    const int base = (n0 / 12) * 12, a0 = n0 % 12;
    const int a1 = (a0 % 2 == 0) ? a0 + 1 : a0 - 1;
    const int a2 = (a1 < 6) ? a1 + 6 : a1 - 6;
    const int a3 = (a2 % 2 == 0) ? a2 + 1 : a2 - 1;
    const int hop[4] = { a0, a1, a2, a3 };
    double sum = 0, low = 1e300;
    int peaks = 1;

    for (g = 0; g < 4; g++) {
      const double v = p[g][(nbiot_nprach_sc_offset + base + hop[g]) % 48];
      sum += v;

      if (v < low) low = v;

      /* a tone or a data transmission elsewhere in the band leaks a little into
       * every bin: a preamble is (nearly) the strongest one at each hop */
      for (sc = 0; sc < nbiot_nprach_num_sc && sc < 48; sc++)
        if (v < REF_NPRACH_PEAK_TH * p[g][(nbiot_nprach_sc_offset + sc) % 48]) peaks = 0;
    }

    if (sum > best && low > REF_NPRACH_GROUP_TH * median && peaks) {
      best = sum;
      best_n0 = n0;
    }
  }

  if (best_n0 < 0 || best < REF_NPRACH_SUM_TH * median)
    return 0;

  nbiot_nprach_sfn = start / 10;
  *preamble_index  = best_n0;
  *timing_advance  = 0;
  *rnti            = 1 + nbiot_nprach_sfn / 4;
  return 1;
}
