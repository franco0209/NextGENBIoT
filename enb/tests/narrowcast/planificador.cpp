/* nextGeNBIot: qué emite la bajada en cada subtrama según las órdenes del MAC, conducida por el mismo código que usa el eNB
 * (nb/radio/ordenes.hpp y nb/phy/dl). Fija el comportamiento de las máquinas de estado de SIB1, SIB2/3, NPDCCH y NPDSCH.
 * Las huellas incluyen el espaciado de subportadora que el RAR deja para el Msg3, que OAI leía al emitirlo: aquí lo
 * calcula la prueba (el MAC propio siempre pide 15 kHz).
 *
 * Argumentos: PCI modo crs rel13_5. Para cada schedulingInfoSIB1 (0..11) simula 160 tramas con órdenes al azar y
 * escribe una línea:  huella PCI modo crs rel13_5 info SIB1 resto
 * con la huella de las subtramas de SIB1 (TS 36.213 16.4.1.3) y la del resto.
 * No pide lo que OAI hacía mal (docs/correcciones.md): O16 y O18 los comprueba nb/pruebas/transmisor.cpp; O20, este mismo
 * programa con un quinto argumento cualquiera. */
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include "ordenes.hpp"

enum { FFT = 512, REJILLA = 14 * FFT };
static nb::radio::Ordenes ordenes;
static int32_t rejilla[REJILLA];
static const uint8_t *rar_ultimo;
static uint8_t espaciado_msg3;

static void aplicar(const nb_mac_bajada_t &b) { ordenes.aplicar(b, [](auto...) {}); }
static void npdsch(uint16_t rnti, const uint8_t *pdu, int bits, int nsf, int rep)
{
  if (ordenes.npdsch(rnti, pdu, bits, nsf, nb::radio::REPETICIONES[rep]) && rnti <= 256) rar_ultimo = pdu;
}
static void emitir(int trama, int sf)
{
  memset(rejilla, 0, sizeof rejilla);
  if (nb_dl_subtrama(trama, sf, ordenes.mib, rejilla) != NB_DL_HECHO_RAR || !rar_ultimo) return;
  int h = 0;
  while (h < 12 && rar_ultimo[h] & 0x80) h++;
  espaciado_msg3 = rar_ultimo[h + 2] >> 3 & 1;
}

static uint64_t estado_azar;
static uint32_t azar(void)
{
  estado_azar ^= estado_azar << 13;
  estado_azar ^= estado_azar >> 7;
  estado_azar ^= estado_azar << 17;
  return (uint32_t)(estado_azar >> 16);
}

static void sumar(uint64_t *h, const void *p, size_t n)
{
  const uint8_t *b = static_cast<const uint8_t *>(p);
  for (size_t i = 0; i < n; i++) *h = (*h ^ b[i]) * 1099511628211ull;
}

/* TS 36.213 16.4.1.3: subtrama 4 de tramas alternas, 16 tramas desde la de inicio, cada 256/repeticiones tramas */
static int es_sib1(int pci, int info, int trama, int sf)
{
  const int rep = info % 3 == 0 ? 4 : info % 3 == 1 ? 8 : 16, periodo = 256 / rep;
  const int inicio = rep == 4 ? 16 * (pci % 4) : rep == 8 ? 16 * (pci % 2) : pci % 2;
  const int t = trama % periodo;
  return sf == 4 && t >= inicio && t < inicio + 16 && (t - inicio) % 2 == 0;
}

static const int TBS[] = {16, 24, 32, 40, 56, 72, 88, 104, 120, 136, 144, 152, 176, 208, 224, 256, 280, 296,
                          328, 344, 376, 392, 408, 424, 440, 456, 472, 504, 536, 568, 584, 616, 648, 680};
#define NTBS ((int)(sizeof TBS / sizeof TBS[0]))

struct pendiente_t { int cuando, rar, rnti, bits, rep, nsf; uint8_t *sdu; };

/* O20: una DCI de RAR para otro UE no puede cambiar el RAR del primero, ni si ya se está mandando (caso 0) ni si aún no
 * ha empezado (caso 1, en el que además OAI lo trataba como datos y se caía). Se compara, desde que acaba la segunda DCI,
 * con lo que se emite sin ella. */
static int prueba_o20()
{
  enum { K = 400 };
  static uint64_t h[2][K];
  static uint8_t rar[96] = {0x45, 0, 0x08};   /* sin más subcabeceras; espaciado del Msg3 = 1 */
  int mal = 0;
  for (int i = 3; i < 96; i++) rar[i] = (uint8_t)azar();
  for (int caso = 0; caso < 2; caso++) {
    const int k_rar = caso == 0 ? 20 : 40, k_otra = caso == 0 ? 60 : 20;
    int espaciado[2] = {0, 0}, distintas = 0, vacias = 0;
    for (int vez = -1; vez < 2; vez++) {   /* -1: de calentamiento; 0: sin la otra DCI; 1: con ella */
      espaciado_msg3 = 7;
      for (int k = 0; k < K; k++) {
        if (k == 5 || (k == k_otra && vez == 1)) {
          nb_mac_bajada_t b{};
          b.que = NB_MAC_DCI_N1;
          b.rnti_tipo = 1;
          b.rnti = k == 5 ? 10 : 20;
          aplicar(b);
        }
        if (k == k_rar) npdsch(10, rar, 256, 1, 6);   /* R = 64 */
        emitir(100 + k / 10, k % 10);
        if (vez < 0) continue;
        h[vez][k] = 1469598103934665603ull;
        sumar(&h[vez][k], rejilla, sizeof rejilla);
      }
      if (vez >= 0) espaciado[vez] = espaciado_msg3;
    }
    const int desde = (k_otra > k_rar ? k_otra : k_rar) + (caso == 0 ? 10 : 0);
    for (int k = desde; k < K; k++) distintas += h[0][k] != h[1][k];
    /* que haya RAR que comparar: con él, la subtrama no es igual que 200 después */
    for (int k = desde; k < desde + 20; k++) vacias += k % 10 && k % 10 != 5 && h[0][k] == h[0][k + 200];
    const int bien = !distintas && !vacias && espaciado[0] == 1 && espaciado[1] == 1;
    printf("o20 caso %d: %d subtramas distintas, %d sin RAR, espaciado %d %d: %s\n", caso, distintas, vacias,
            espaciado[0], espaciado[1], bien ? "bien" : "MAL");
    mal |= !bien;
  }
  return mal;
}

int main(int argc, char **argv)
{
  if (argc != 5 && argc != 6) return 2;
  const int pci = atoi(argv[1]), modo = atoi(argv[2]), crs = atoi(argv[3]), rel = atoi(argv[4]);
  nb_dl_celda_t celda{};
  celda.pci = pci;
  celda.modo = modo;
  celda.amp = 512;
  celda.n_rb = 25;
  celda.prb = 22;
  celda.fft = FFT;
  celda.cp0 = 40;
  celda.cp = 36;
  celda.escala = 2;
  celda.rel13_5 = rel;
  celda.crs_lte = modo < 2 && crs;
  if (nb_dl_configurar(&celda) != 0) return 2;
  ordenes.rmax_acceso = 16;

  static uint8_t mib[8], sib1[96], sib23[96], bloques[16][96];
  static pendiente_t cola[64];
  int pendientes = 0, bloque = 0, ultimo_sib23 = -1000;
  ordenes.mib = mib;

  if (argc == 6) {
    estado_azar = 0x9E3779B97F4A7C15ull;
    return prueba_o20();
  }

  int rar_hasta = -1;   /* hasta cuándo puede haber un RAR pendiente o en curso */
  for (int info = 0; info < 12; info++) {
    estado_azar = 0x9E3779B97F4A7C15ull ^ ((uint64_t)pci << 32) ^ ((uint64_t)modo << 24) ^ ((uint64_t)crs << 20) ^
                  ((uint64_t)rel << 16) ^ (uint64_t)info;
    for (int i = 0; i < 8; i++) azar();
    uint64_t h_sib1 = 1469598103934665603ull, h_resto = h_sib1;
    ultimo_sib23 = -1000;
    rar_hasta -= 1600;
    for (size_t i = 0; i < sizeof sib1; i++) sib1[i] = (uint8_t)azar();
    ordenes.info_sib1 = info;
    nb_mac_bajada_t orden{};
    orden.que = NB_MAC_SIB1;
    orden.pdu = sib1;
    aplicar(orden);

    const int inicio = (1000 + 160 * info) % 1024;   /* cruza la trama 1023 */
    for (int k = 0; k < 1600; k++) {
      const int trama = (inicio + k / 10) % 1024, sf = k % 10;
      if (sf == 0 && azar() % 8 == 0)
        for (int i = 0; i < 5; i++) mib[i] = (uint8_t)azar();
      if (sf == 0 && azar() % 16 == 0) sib1[azar() % sizeof sib1] ^= (uint8_t)(1 + azar() % 255);
      if (azar() % 120 == 0) {   /* SIB2/3 */
        for (size_t i = 0; i < sizeof sib23; i++) sib23[i] = (uint8_t)azar();
        nb_mac_bajada_t b{};
        b.que = NB_MAC_DATOS;
        b.rnti = 0xFFFF;
        b.bits = TBS[azar() % NTBS];
        b.dci.recurso = azar() % 2 ? 2 : 8;
        /* OAI lee un SIB2/3 nulo si llega antes de su primera subtrama y se cae: el nulo, solo lejos del anterior */
        const int nulo = azar() % 10 == 0 && k - ultimo_sib23 > 60;
        b.pdu = nulo ? nullptr : sib23;
        aplicar(b);
        if (!nulo) ultimo_sib23 = k;
      }
      if (azar() % 40 == 0) {   /* una DCI: RAR, datos o subida */
        int clase = azar() % 3;
        if (clase == 0 && k <= rar_hasta) clase = 2;   /* otra DCI de RAR con uno a medias: OAI lo estropeaba (O20) */
        if (clase < 2) {
          nb_mac_bajada_t b{};
          b.que = NB_MAC_DCI_N1;
          b.rnti_tipo = clase == 0 ? 1 : (azar() % 2 ? 0 : 2);
          b.rnti = clase == 0 ? 1 + azar() % 60 : 0x101 + azar() % 100;
          b.dci.retardo = azar() % 8;
          b.dci.recurso = azar() % 8;
          b.dci.mcs = azar() % 13;
          b.dci.rep = azar() % 16;
          b.dci.ndi = azar() % 2;
          b.dci.ack = azar() % 16;
          /* Rmax 16 para el RAR y los datos con rnti_tipo 0, 4 para los demás: R = 0 no lo manda el MAC (O19) */
          b.dci.dci_rep = azar() % (b.rnti_tipo == 2 ? 3 : 4);
          if (b.rnti_tipo != 2) b.dci.dci_rep %= 2;   /* R = 2 o 4: OAI fallaba con más (O16) */
          aplicar(b);
          if (pendientes < 64) {   /* el NPDSCH llega unas subtramas después, como lo programa el MAC */
            pendiente_t *p = &cola[pendientes++];
            p->cuando = k + 1 + azar() % 20;
            p->rar = clase == 0;
            p->rnti = b.rnti;
            p->bits = TBS[azar() % NTBS];
            p->rep = azar() % 7;   /* 1..64 */
            p->nsf = 1 + azar() % 10;
            /* Con varias subtramas, R <= 4: OAI cortaba el bloque con más (O18). Con una, hasta 64 */
            if (p->nsf > 1) p->rep %= 3;
            if (p->rar) rar_hasta = p->cuando + 20 + 3 * (1 << p->rep) * p->nsf;
            p->sdu = bloques[bloque++ % 16];
            for (int i = 0; i < 96; i++) p->sdu[i] = (uint8_t)azar();
            if (p->rar) p->sdu[0] = (uint8_t)(azar() & 0x7F);   /* cabecera MAC del RAR sin más subcabeceras */
          }
        } else {
          nb_mac_dci_t d{};
          const uint16_t rnti = 0x100 + azar() % 100;
          d.tono = azar() % 64;
          d.recurso = azar() % 8;
          d.retardo = azar() % 4;
          d.mcs = azar() % 16;
          const int rv = azar() % 2;   /* el MAC propio siempre manda 0 */
          d.rep = azar() % 8;
          d.ndi = azar() % 2;
          d.dci_rep = azar() % 3;
          const auto x = nb::radio::dci_n0(d, rv);
          nb_dl_dci(rnti, x.data(), nb::radio::BITS_DCI, nb::radio::repeticiones_dci(d.dci_rep, nb::radio::RMAX_MODEM), 0);
        }
      }
      for (int i = 0; i < pendientes;) {
        pendiente_t *p = &cola[i];
        if (p->cuando != k) { i++; continue; }
        npdsch(p->rnti, p->sdu, p->bits, p->nsf, p->rep);
        cola[i] = cola[--pendientes];
      }
      emitir(trama, sf);
      uint64_t *h = es_sib1(pci, info, trama, sf) ? &h_sib1 : &h_resto;
      sumar(h, rejilla, sizeof rejilla);
      sumar(&h_resto, &espaciado_msg3, 1);
    }
    printf("huella %d %d %d %d %d %016llx %016llx\n", pci, modo, crs, rel, info,
            (unsigned long long)h_sib1, (unsigned long long)h_resto);
  }
  return 0;
}
