// nextGeNBIot: el SIB1 de la máquina de estados nueva (nb/phy/dl/transmisor.hpp) en todas las celdas. Cada subtrama de
// SIB1 (TS 36.213 16.4.1.3) tiene que llevar su octava parte del bloque codificado y aleatorizado en la primera trama de
// su repetición (TS 36.211 10.2.3.1), y ninguna otra subtrama 4 puede llevar SIB1. Es la comprobación de O17: OAI no
// codificaba el SIB1 cuando esa trama no era la 0 ni la 1. Sin el eNB; la ejecuta tests/narrowcast/bajada.py.
//
// También, el orden y la aleatorización de las repeticiones del NPDCCH y del NPDSCH, con R de 1 a 2048 (O16 y O18), y la del
// NPDCCH en cualquier candidato del espacio de búsqueda, con SIB2/3 por medio (O21).
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <random>
#include <utility>
#include <vector>
#include "../phy/dl/nb_dl.h"

namespace {
constexpr int TBS_SIB1[12] = {208, 208, 208, 328, 328, 328, 440, 440, 440, 680, 680, 680};   // TS 36.213 16.4.1.5.2
std::mt19937_64 azar(17);

// La subtrama 4 que tendría que salir: solo SIB1 (si bits no es nulo) y NRS
void esperada(const uint8_t *bits, int l_inicio, int32_t *lte) {
  nb_dl_prb_t g;
  std::memset(&g, 0, sizeof g);
  if (bits) nb_dl_mapear(&g, bits, l_inicio, 0, 12);
  nb_dl_nrs(&g, 4);
  nb_dl_colocar(&g, 4, lte);
}

// Subtramas que puede usar un NPDCCH o un NPDSCH: ni NPBCH, ni NPSS, ni NSSS, ni SIB1 (aquí no hay SIB2/3)
bool libre(int pci, int info, int trama, int sf) {
  if (sf == 0 || sf == 5 || (sf == 9 && trama % 2 == 0)) return false;
  const int rep = info % 3 == 0 ? 4 : info % 3 == 1 ? 8 : 16;
  const int inicio = rep == 4 ? 16 * (pci % 4) : rep == 8 ? 16 * (pci % 2) : pci % 2, t = trama % (256 / rep);
  return !(sf == 4 && t >= inicio && t < inicio + 16 && (t - inicio) % 2 == 0);
}

struct cuenta { long subtramas = 0, mal = 0, envios = 0, envios_mal = 0; };

// Manda un NPDSCH (nsf > 0) o un NPDCCH (nsf = 0) con R repeticiones y compara cada subtrama libre con la que pide
// TS 36.211, y las 30 siguientes, que tienen que quedar sin datos:
//  - NPDSCH (10.2.3): cada subtrama del bloque sale min(R, 4) veces seguidas; el bloque entero se repite
//    hasta sumar R, y la aleatorización se reinicia, sobre los bits codificados, al empezar cada vuelta.
//  - NPDCCH (10.2.5): R veces la misma subtrama, con la aleatorización reiniciada cada 4.
void repeticiones(const nb_dl_celda_t &c, int info, int canal, int nsf, int R, cuenta &n) {
  const int l_inicio = c.modo >= 2 ? 0 : 3, G = c.modo >= 2 ? 320 : 236;
  const bool dci = nsf == 0;
  const int N = dci ? 1 : nsf, m = dci ? 4 : R < 4 ? R : 4;
  const int total = N * R, vuelta = N * m, bytes = 2 + int(azar() % 84);
  const uint16_t rnti = uint16_t(1 + azar() % 65000);
  uint8_t pdu[85];
  for (auto &b : pdu) b = uint8_t(azar());
  static std::vector<uint8_t> e(3200), s(3200);
  static std::vector<int32_t> lte(14 * 512), ref(14 * 512);
  if (dci) {
    nb_dl_codificar_dci(pdu, 23, rnti, e.data(), G);
    nb_dl_dci(rnti, pdu, 23, R, 0);
  } else {
    nb_dl_codificar_npdsch(pdu, bytes, e.data(), N * G);
    nb_dl_npdsch(canal, rnti, pdu, 8 * bytes, N, R);
  }
  long mal = 0;
  int t = int(azar() % 10240);
  for (int j = 0; j < total + 30; t = (t + 1) % 10240) {
    const int trama = t / 10, sf = t % 10;
    nb_dl_subtrama(trama, sf, nullptr, lte.data());
    if (!libre(c.pci, info, trama, sf)) continue;
    if (j < total && j % vuelta == 0)
      nb_dl_aleatorizar(e.data(), s.data(), N * G, dci ? nb_dl_cinit_npdcch(sf) : nb_dl_cinit_npdsch(rnti, trama, sf, 0));
    nb_dl_prb_t g;
    std::memset(&g, 0, sizeof g);
    if (j < total) nb_dl_mapear(&g, &s[size_t(G * (dci ? 0 : j % vuelta / m))], l_inicio, 0, 12);
    nb_dl_nrs(&g, sf);
    nb_dl_colocar(&g, sf, ref.data());
    mal += std::memcmp(lte.data(), ref.data(), lte.size() * sizeof(int32_t)) != 0;
    j++;
    n.subtramas++;
  }
  n.mal += mal;
  n.envios++;
  if (mal && n.envios_mal++ < 5)
    std::printf("distinta: %s, PCI %d, modo %d, N_SF %d, R %d: %ld subtramas\n", dci ? "NPDCCH" : "NPDSCH", c.pci, c.modo, nsf,
                R, mal);
}

// Una DCI en el candidato u de un espacio de búsqueda que empieza en k0. TS 36.213 16.6: el candidato empieza en la
// subtrama u R de las que quedan sin contar NPBCH, NPSS, NSSS, SIB1 ni SI. TS 36.211 10.2.5.2: la aleatorización se
// reinicia en k0 y cada 4 de esas subtramas, con el número de subtrama de ese momento, lleve o no esta DCI.
void candidato(const nb_dl_celda_t &c, int info, int R, int u, cuenta &n) {
  const int G = c.modo >= 2 ? 320 : 236, l_inicio = c.modo >= 2 ? 0 : 3;
  const uint16_t rnti = uint16_t(1 + azar() % 65000);
  uint8_t pdu[3] = {uint8_t(azar()), uint8_t(azar()), uint8_t(azar())}, si[85];
  for (auto &b : si) b = uint8_t(azar());
  static std::vector<uint8_t> e(320), s(320);
  static std::vector<int32_t> lte(14 * 512), ref(14 * 512);
  nb_dl_codificar_dci(pdu, 23, rnti, e.data(), G);
  const int k0 = int(azar() % 10240), antes = int(azar() % 20), con_si = int(azar() % 2), donde_si = int(azar() % 24) - 8;
  long mal = 0;
  int si_quedan = 0, sf_grupo = 0;
  for (int d = -8 - antes, j = 0; j < (u + 1) * R + 6; d++) {
    const int t = (k0 + d + 20480) % 10240, trama = t / 10, sf = t % 10;
    if (con_si && d == donde_si) { nb_dl_sib23(si, 680, 8); si_quedan = 8; }
    bool toca = libre(c.pci, info, trama, sf);
    if (toca && si_quedan) { si_quedan--; toca = false; }
    if (toca && d >= 0 && j == u * R) {
      uint8_t suya[3];                               // la DCI se copia: quien la manda puede perderla enseguida
      std::memcpy(suya, pdu, sizeof suya);
      nb_dl_dci(rnti, suya, 23, R, d);
      std::memset(suya, 0xA5, sizeof suya);
    }
    nb_dl_subtrama(trama, sf, nullptr, lte.data());
    if (!toca || d < 0) continue;
    if (j % 4 == 0) sf_grupo = sf;
    const bool con_dci = j >= u * R && j < (u + 1) * R;
    nb_dl_aleatorizar(e.data(), s.data(), G, nb_dl_cinit_npdcch(sf_grupo));
    nb_dl_prb_t g;
    std::memset(&g, 0, sizeof g);
    if (con_dci) nb_dl_mapear(&g, s.data(), l_inicio, 0, 12);
    nb_dl_nrs(&g, sf);
    nb_dl_colocar(&g, sf, ref.data());
    mal += std::memcmp(lte.data(), ref.data(), lte.size() * sizeof(int32_t)) != 0;
    j++;
    n.subtramas++;
  }
  n.mal += mal;
  n.envios++;
  if (mal && n.envios_mal++ < 5) std::printf("distinta: candidato %d, R %d, PCI %d, modo %d: %ld subtramas\n", u, R, c.pci, c.modo, mal);
}
}  // namespace

int main() {
  std::vector<int32_t> lte(14 * 512), ref(14 * 512);
  std::vector<uint8_t> e(3200), s(3200);
  long casos = 0, sib1 = 0, mal = 0;
  for (int pci = 0; pci < 504; pci++)
    for (int modo : {0, 3})
      for (int rel = 0; rel < 2; rel++) {
        const nb_dl_celda_t c{pci, modo, 512, 25, 22, 512, 40, 36, 2, rel, 0};
        if (nb_dl_configurar(&c)) return 2;
        const int l_inicio = modo >= 2 ? 0 : 3, G = modo >= 2 ? 320 : 236;
        for (int info = 0; info < 12; info++) {
          uint8_t pdu[85];
          for (auto &b : pdu) b = uint8_t(azar());
          nb_dl_sib1(pdu, TBS_SIB1[info], info);
          const int rep = info % 3 == 0 ? 4 : info % 3 == 1 ? 8 : 16, periodo = 256 / rep;
          const int inicio = rep == 4 ? 16 * (pci % 4) : rep == 8 ? 16 * (pci % 2) : pci % 2;
          const int desde = int(azar() % 1024);
          for (int k = 0; k < 2 * periodo; k++) {   // dos repeticiones, empezando en una trama cualquiera
            const int trama = (desde + k) % 1024, t = trama % periodo;
            const bool toca = t >= inicio && t < inicio + 16 && (t - inicio) % 2 == 0;
            // Solo se juzgan las subtramas posteriores a la primera trama de su repetición dentro de la prueba
            const bool vista = toca && k >= t - inicio;
            if (toca && !vista) { nb_dl_subtrama(trama, 4, nullptr, lte.data()); continue; }
            if (vista) {
              const int primera = (trama - (t - inicio) + 1024) % 1024;
              nb_dl_codificar_npdsch(pdu, TBS_SIB1[info] / 8, e.data(), 8 * G);
              nb_dl_aleatorizar(e.data(), s.data(), 8 * G, nb_dl_cinit_npdsch(0xFFFF, primera, 4, rel));
            }
            esperada(vista ? &s[size_t(G * ((trama % 16) / 2))] : nullptr, l_inicio, ref.data());
            nb_dl_subtrama(trama, 4, nullptr, lte.data());
            casos++;
            sib1 += vista;
            if (std::memcmp(lte.data(), ref.data(), lte.size() * sizeof(int32_t)) && mal++ < 5)
              std::printf("distinta: PCI %d, modo %d, rel13_5 %d, info %d, trama %d (%s)\n", pci, modo, rel, info, trama,
                          vista ? "SIB1" : "sin SIB1");
          }
        }
      }
  std::printf("%ld subtramas 4 comprobadas, %ld con SIB1, %ld distintas\n", casos, sib1, mal);

  cuenta npdcch, npdsch, busqueda;
  for (const auto &[pci, modo] : {std::pair{0, 3}, {251, 0}, {503, 3}}) {
    const nb_dl_celda_t c{pci, modo, 512, 25, 22, 512, 40, 36, 2, 1, 0};
    if (nb_dl_configurar(&c)) return 2;
    uint8_t pdu[85] = {};
    const int info = pci % 12;
    nb_dl_sib1(pdu, TBS_SIB1[info], info);
    for (int R : {1, 2, 4, 8, 16, 32, 64, 128, 192, 256, 384, 512, 768, 1024, 1536, 2048}) {   // TS 36.213 16.4.1.3-2
      if ((R & (R - 1)) == 0) repeticiones(c, info, 0, 0, R, npdcch);
      for (int nsf : {1, 2, 3, 4, 5, 6, 8, 10})
        if (R <= 128 || nsf == 1 || nsf == 3 || nsf == 10)
          repeticiones(c, info, nsf % 2 ? NB_DL_RAR : NB_DL_DATOS, nsf, R, npdsch);
    }
    for (int vez = 0; vez < 20; vez++)
      for (int Rmax : {1, 2, 4, 8, 16, 64})
        for (int R = Rmax >= 8 ? Rmax / 8 : 1; R <= Rmax; R *= 2)
          for (int u = 0; u < Rmax / R; u++) candidato(c, info, R, u, busqueda);
  }
  for (const auto &[nombre, n] : {std::pair{"NPDCCH", npdcch}, {"NPDSCH", npdsch}, {"NPDCCH por candidatos", busqueda}})
    std::printf("%s: %ld envíos y %ld subtramas comprobados; %ld envíos y %ld subtramas distintos\n", nombre, n.envios,
                n.subtramas, n.envios_mal, n.mal);
  if (mal || npdcch.mal || npdsch.mal || busqueda.mal) return 1;
  std::printf("transmisor PASS\n");
  return 0;
}
