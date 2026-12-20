/* Prueba de la radio falsa de captura sin OAI: simula las llamadas de lte-softmodem.
 * Uso: prueba_captura <dir> <variante>. La variante 1 cambia una muestra del tercer bloque;
 * la 2 transmite solo ceros (emisión trivial). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "common_lib.h"

int device_init(openair0_device *device, openair0_config_t *cfg);

#define N 7680

int main(int argc, char **argv) {
  static int16_t bloque[2 * N], rx[2 * 768];
  openair0_config_t cfg[1];
  openair0_device dev;
  void *tx[1] = { bloque }, *rxp[1] = { rx };
  openair0_timestamp ts = -1;
  int b, i, variante;
  if (argc != 3) { fprintf(stderr, "uso: %s <dir> <variante>\n", argv[0]); return 64; }
  variante = atoi(argv[2]);
  memset(cfg, 0, sizeof cfg);
  memset(&dev, 0, sizeof dev);
  cfg[0].sample_rate = 7.68e6;
  cfg[0].rx_num_channels = 1;
  cfg[0].tx_num_channels = 1;
  setenv("NB_CAPTURA_DIR", argv[1], 1);
  setenv("NB_CAPTURA_DESDE", "7680", 1);
  setenv("NB_CAPTURA_MUESTRAS", "15360", 1);
  if (device_init(&dev, cfg) != 0) return 1;
  if (dev.trx_read_func(&dev, &ts, rxp, 768, 1) != 768 || ts != 0) return 2;
  if (dev.trx_read_func(&dev, &ts, rxp, 768, 1) != 768 || ts != 768) return 3;
  for (b = 0; b < 4; b++) {
    for (i = 0; i < 2 * N; i++) bloque[i] = (int16_t)((i * 7 + b * 13) % 2001 - 1000);
    if (variante == 1 && b == 2) bloque[100] += 5;
    if (variante == 2) memset(bloque, 0, sizeof bloque);
    if (dev.trx_write_func(&dev, (openair0_timestamp)b * N, tx, N, 0, 0) != N) return 4;
  }
  dev.trx_end_func(&dev);
  return 0;
}
