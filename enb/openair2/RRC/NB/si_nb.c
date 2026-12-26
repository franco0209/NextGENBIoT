/* nextGeNBIot (2026): ver si_nb.h */
#include <stdio.h>
#include "si_nb.h"
#include "codec_si_nb.h"
#include "nb_registro.h"
#include "assertions.h"

/* mib_de, sib1_de: lo que cambia con el tiempo en cada uno, como quedó en su última codificación */
static struct {
  uint8_t mib[NB_SI_MIB_BYTES], sib1[NB_SI_BYTES], sib23[NB_SI_BYTES];
  uint32_t mib_de, sib1_de;
} si;

const uint8_t *nb_si_mib(uint32_t trama, uint32_t hipertrama)
{
  const uint32_t de = hipertrama % 4 << 4 | trama / 64;
  if (de != si.mib_de) AssertFatal(nb_codec_mib(si.mib, sizeof si.mib, nb_ajustes(), trama, hipertrama), "MIB-NB sin codificar\n");
  si.mib_de = de;
  return si.mib;
}

const uint8_t *nb_si_sib1(uint32_t hipertrama)
{
  const uint32_t de = hipertrama / 4;
  if (de != si.sib1_de) AssertFatal(nb_codec_sib1(si.sib1, sizeof si.sib1, nb_config(), nb_ajustes(), hipertrama), "SIB1-NB sin codificar\n");
  si.sib1_de = de;
  return si.sib1;
}

const uint8_t *nb_si_sib23(void) { return si.sib23; }

static void ver(const char *cual, const uint8_t *pdu, int n)
{
  char hex[2 * NB_SI_BYTES + 1];
  while (n > 1 && !pdu[n - 1]) n--;          /* el relleno */
  for (int i = 0; i < n; i++) sprintf(hex + 2 * i, "%02x", pdu[i]);
  LOG_I(RRC, "%s: %s\n", cual, hex);
}

void nb_si_iniciar(void)
{
  si.mib_de = si.sib1_de = UINT32_MAX;       /* que se codifiquen */
  ver("MIB-NB", nb_si_mib(0, 0), sizeof si.mib);
  ver("SIB1-NB", nb_si_sib1(0), sizeof si.sib1);
  AssertFatal(nb_codec_sib23(si.sib23, sizeof si.sib23, nb_config(), nb_ajustes()), "SIB2/3-NB sin codificar\n");
  ver("SIB2/3-NB", si.sib23, sizeof si.sib23);
}
