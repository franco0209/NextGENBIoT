// nextGeNBIot: el SIB1 de la máquina de estados nueva (nb/phy/dl/transmisor.hpp) en todas las celdas. Cada subtrama de
// SIB1 (TS 36.213 16.4.1.3) tiene que llevar su octava parte del bloque codificado y aleatorizado en la primera trama de
// su repetición (TS 36.211 10.2.3.1), y ninguna otra subtrama 4 puede llevar SIB1. Es la comprobación de O17: OAI no
// codificaba el SIB1 cuando esa trama no era la 0 ni la 1. Sin el eNB; la ejecuta tests/narrowcast/bajada.py.
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <random>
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
  if (mal) return 1;
  std::printf("transmisor PASS\n");
  return 0;
}
