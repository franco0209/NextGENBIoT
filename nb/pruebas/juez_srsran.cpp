// nextGeNBIot: decodifica con la biblioteca de srsRAN 4G lo que manda nb/phy/dl con R repeticiones (O16 y O18,
// docs/correcciones.md). El receptor (extracción de elementos, aleatorización, adaptación de tasa, Viterbi y CRC) es ajeno.
// La regla de cuándo se reinicia la aleatorización es de TS 36.211 10.2.3.1 y 10.2.5.2: aquí se le dice a srsRAN la
// subtrama de inicio de cada vuelta, porque su propio receptor de UE promedia vueltas con aleatorizaciones distintas y
// no sirve con R > 4. Cada copia se decodifica sola: una subtrama fuera de sitio basta para que falle.
// Se construye y ejecuta con tools/juez-srsran.sh.
#include <complex>
#include <cstdio>
#include <cstring>
#include <random>
#include <vector>
extern "C" {
#include "srsran/phy/phch/npdcch.h"
#include "srsran/phy/phch/npdsch.h"
}
#include "nb_dl.h"

namespace {
using cf = std::complex<float>;
constexpr int RE = 14 * 12, FFT = 512;
std::mt19937_64 azar(99);

// Dónde cae cada elemento del PRB en la rejilla LTE y con qué giro, según nb_dl_colocar
struct lector {
  int pos[10][RE];
  cf giro[10][RE];
  bool preparar() {
    std::vector<int32_t> lte(14 * FFT);
    for (int sf = 0; sf < 10; sf++)
      for (int k = 0; k < 12; k++) {
        nb_dl_prb_t g;
        std::memset(&g, 0, sizeof g);
        for (auto &l : g.re) l[k][0] = 512;
        std::fill(lte.begin(), lte.end(), 0);
        nb_dl_colocar(&g, sf, lte.data());
        for (int l = 0; l < 14; l++) {
          int n = 0;
          for (int i = 0; i < FFT; i++)
            if (lte[size_t(l * FFT + i)]) { pos[sf][l * 12 + k] = l * FFT + i; n++; }
          if (n != 1) return false;
          giro[sf][l * 12 + k] = valor(lte, pos[sf][l * 12 + k]);
        }
      }
    return true;
  }
  static cf valor(const std::vector<int32_t> &x, int i) {
    int16_t v[2];
    std::memcpy(v, &x[size_t(i)], 4);
    return {float(v[0]), float(v[1])};
  }
  void leer(const std::vector<int32_t> &lte, int sf, cf *s) const {
    for (int i = 0; i < RE; i++) s[i] = valor(lte, pos[sf][i]) / giro[sf][i];
  }
};

bool libre(int trama, int sf) { return sf != 0 && sf != 5 && !(sf == 9 && trama % 2 == 0); }   // sin SIB
struct recibida { int trama, sf; std::vector<cf> s; };

// Las n subtramas libres siguientes
std::vector<recibida> recibir(const lector &lec, int n) {
  std::vector<int32_t> lte(14 * FFT);
  std::vector<recibida> r;
  for (int t = int(azar() % 10240); int(r.size()) < n; t = (t + 1) % 10240) {
    nb_dl_subtrama(t / 10, t % 10, nullptr, lte.data());
    if (!libre(t / 10, t % 10)) continue;
    r.push_back({t / 10, t % 10, std::vector<cf>(RE)});
    lec.leer(lte, t % 10, r.back().s.data());
  }
  return r;
}
struct cuenta { long envios = 0, envios_mal = 0, copias = 0, copias_mal = 0; };
void anotar(cuenta &c, const char *que, int pci, int nsf, int R, long copias, long mal) {
  c.envios++;
  c.copias += copias;
  c.copias_mal += mal;
  if (mal && c.envios_mal++ < 3) std::printf("no decodifica: %s, PCI %d, N_SF %d, R %d: %ld de %ld copias\n", que, pci, nsf, R, mal, copias);
}
}  // namespace

int main() {
  cuenta dci, datos;
  long control = 0, control_ok = 0;   // con la aleatorización de otra vuelta no puede decodificar
  std::vector<cf> unos(RE * 10, cf(1, 0));
  cf_t *ce[SRSRAN_MAX_PORTS] = {};
  ce[0] = reinterpret_cast<cf_t *>(unos.data());
  for (int pci : {0, 251, 503}) {
    const nb_dl_celda_t c{pci, 3, 512, 25, 22, FFT, 40, 36, 2, 1, 0};
    if (nb_dl_configurar(&c)) return 2;
    nb_dl_sib1(nullptr, 0, -1);   // sin SIB1
    static lector lec;
    if (!lec.preparar()) return 2;
    srsran_nbiot_cell_t cel;
    std::memset(&cel, 0, sizeof cel);
    cel.base.nof_prb = 1;
    cel.base.nof_ports = 1;
    cel.base.id = uint32_t(pci);
    cel.base.cp = SRSRAN_CP_NORM;
    cel.n_id_ncell = uint32_t(pci);
    cel.nof_ports = 1;
    cel.mode = SRSRAN_NBIOT_MODE_STANDALONE;
    static srsran_npdcch_t cch;
    static srsran_npdsch_t sch;
    if (srsran_npdcch_init(&cch) || srsran_npdcch_set_cell(&cch, cel) || srsran_npdsch_init(&sch) || srsran_npdsch_set_cell(&sch, cel)) return 2;

    for (int R : {1, 2, 4, 8, 16, 32, 64, 128}) {
      {   // NPDCCH: la DCI N1 empieza por un 1
        uint8_t pdu[3] = {uint8_t(0x80 | azar()), uint8_t(azar()), uint8_t(azar() & 0xFE)};
        const uint16_t rnti = uint16_t(1 + azar() % 65000);
        nb_dl_dci(rnti, pdu, 23, R, 0);
        const auto r = recibir(lec, R);
        long mal = 0;
        for (int j = 0; j < R; j++) {
          auto s = r[size_t(j)].s;
          srsran_dci_msg_t m;
          std::memset(&m, 0, sizeof m);
          srsran_dci_location_t loc{2, 0};
          uint16_t resto = 0;
          bool ok = !srsran_npdcch_extract_llr(&cch, reinterpret_cast<cf_t *>(s.data()), ce, 0, uint32_t(r[size_t(j / 4 * 4)].sf)) &&
                    !srsran_npdcch_decode_msg(&cch, &m, &loc, SRSRAN_DCI_FORMATN1, &resto) && resto == rnti;
          for (int i = 0; ok && i < 23; i++) ok = m.payload[i] == ((pdu[i / 8] >> (7 - i % 8)) & 1);
          mal += !ok;
        }
        anotar(dci, "NPDCCH", pci, 0, R, R, mal);
      }
      for (int nsf : {1, 2, 3, 4, 5, 6, 8, 10}) {
        const int m = R < 4 ? R : 4, vuelta = nsf * m;
        const int bytes = nsf < 3 ? 8 * nsf : 26 + int(azar() % 60);
        const uint16_t rnti = uint16_t(1 + azar() % 65000);
        uint8_t pdu[85];
        for (auto &b : pdu) b = uint8_t(azar());
        nb_dl_npdsch(nsf % 2 ? NB_DL_RAR : NB_DL_DATOS, rnti, pdu, 8 * bytes, nsf, R);
        const auto r = recibir(lec, nsf * R);
        long mal = 0, copias = 0;
        auto decodifica = [&](int v, int copia, const recibida &inicio) {
          std::vector<cf> s;
          for (int i = 0; i < nsf; i++) {
            const auto &x = r[size_t(v * vuelta + i * m + copia)].s;
            s.insert(s.end(), x.begin(), x.end());
          }
          srsran_ra_nbiot_dl_grant_t g;
          std::memset(&g, 0, sizeof g);
          g.Qm = 2;
          g.mcs[0].mod = SRSRAN_MOD_QPSK;
          g.mcs[0].tbs = 8 * bytes;
          g.nof_sf = uint32_t(nsf);
          g.nof_rep = 1;
          g.start_sfn = uint32_t(inicio.trama);
          g.start_sfidx = uint32_t(inicio.sf);
          g.mode = cel.mode;
          srsran_npdsch_cfg_t cfg;
          std::memset(&cfg, 0, sizeof cfg);
          srsran_npdsch_cfg(&cfg, cel, &g, g.start_sfidx);
          uint8_t rx[SRSRAN_NPDSCH_MAX_TBS_CRC] = {};
          return !srsran_npdsch_decode_rnti(&sch, &cfg, nullptr, reinterpret_cast<cf_t *>(s.data()), ce, 0, rnti,
                                            g.start_sfn, rx, 0) && !std::memcmp(rx, pdu, size_t(bytes));
        };
        for (int v = 0; v < R / m; v++) {
          const auto &ini = r[size_t(v * vuelta)];
          for (int copia = 0; copia < m; copia++, copias++) mal += !decodifica(v, copia, ini);
          const auto &r0 = r[0];
          if (r0.sf != ini.sf || r0.trama % 2 != ini.trama % 2) { control++; control_ok += decodifica(v, 0, r0); }
        }
        anotar(datos, "NPDSCH", pci, nsf, R, copias, mal);
      }
    }
    srsran_npdcch_free(&cch);
    srsran_npdsch_free(&sch);
  }
  std::printf("NPDCCH: %ld envíos, %ld copias; no decodifican %ld envíos, %ld copias\n", dci.envios, dci.copias, dci.envios_mal, dci.copias_mal);
  std::printf("NPDSCH: %ld envíos, %ld copias; no decodifican %ld envíos, %ld copias\n", datos.envios, datos.copias, datos.envios_mal, datos.copias_mal);
  std::printf("control: con la aleatorización de otra vuelta decodifican %ld de %ld\n", control_ok, control);
  const bool bien = !dci.copias_mal && !datos.copias_mal && control > 0 && control_ok == 0;
  std::printf("juez srsRAN %s\n", bien ? "PASS" : "FAIL");
  return !bien;
}
