/* REFERENCIA de las pruebas, no se compila en el eNB: redemodulación del Msg3 que salió al aire el
 * 16-12-2026 (8bb4c94 con OAI_NB_FIX16=1; desde E4, la ganancia es fija y la CFO sale de nb_ajustes()). tests/narrowcast/exactitud.py exige que la actual dé las mismas muestras, bit a bit. */
static void ref_ul_redemod(const int16_t *rx, int16_t *rxF, int frame, int subframe, int bs)
{
  static float c[1024], s[1024];
  static int ready = 0;
  const float g = 1/90.509668f; /* Narrowcast-NB: margen contra saturacion */
  int sy, tn, m, i;
  static double cfo = 0; static int cfo_ok = 0;
  long start = (long)subframe * 7680;
  if (!cfo_ok) { cfo = nb_ajustes()->ul_cfo; cfo_ok = 1; }
  if (!ready) {
    for (i = 0; i < 1024; i++) { c[i] = cosf(2 * (float)M_PI * i / 1024); s[i] = sinf(2 * (float)M_PI * i / 1024); }
    ready = 1;
  }
  for (sy = 0; sy < 14; sy++) {
    float re[512], im[512];
    start += (sy % 7) ? 36 : 40;
    for (m = 0; m < 512; m++) {
      const int p = (int)(((start + m) * 241) & 1023);          /* 1807.5 kHz = 241/1024 de 7.68 MHz */
      const float a = rx[2 * (start + m)], b = rx[2 * (start + m) + 1];
      re[m] = a * c[p] + b * s[p];
      im[m] = b * c[p] - a * s[p];
    }
    const double an = -2 * M_PI * cfo * ((double)frame * 76800 + start + 256) / 7.68e6;
    const float cr = (float)cos(an), ci = (float)sin(an);
    for (tn = 0; tn < 12; tn++) {
      const int step = (2 * (tn - 6) + 1) & 1023;               /* (k + 1/2) * 15 kHz */
      float x = 0, y = 0;
      for (m = 0; m < 512; m++) {
        const int p = (step * m) & 1023;
        x += re[m] * c[p] + im[m] * s[p];
        y += im[m] * c[p] - re[m] * s[p];
      }
      { const float xr = x * cr - y * ci; y = x * ci + y * cr; x = xr; }
      x *= g; y *= g;
      rxF[2 * (bs + sy * 512 + tn)]     = (int16_t)(x > 32767 ? 32767 : x < -32767 ? -32767 : x);
      rxF[2 * (bs + sy * 512 + tn) + 1] = (int16_t)(y > 32767 ? 32767 : y < -32767 ? -32767 : y);
    }
    start += 512;
  }
}
