// nextGeNBIot: la bajada nueva (nb/phy/dl) frente a la de OAI que salió al aire, en todas las celdas posibles.
//
// Con OAI enlazado (bajada.py desde la compilación del eNB) exige el mismo resultado bit a bit en cada caso y escribe
// una huella por grupo. Sin OAI (-DSIN_OAI) solo calcula las huellas del código nuevo: bajada.py las compara con
// bajada_huellas.txt, grabadas con OAI. Así la prueba sigue valiendo cuando la bajada de OAI ya no está en el árbol.
//
// Única diferencia admitida: la NSSS con q = 2 y f = 3, donde OAI manda otra secuencia (O15, docs/correcciones.md).
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <random>
#include <string>
#include <vector>
#include "nb_dl.h"

#ifndef SIN_OAI
extern "C" {
int ref_amp(void);
int ref_fft(void);
int ref_cp0(void);
int ref_cp(void);
void ref_configurar(int pci, int n_rb, int prb);
void ref_npss(int16_t g[14][12][2]);
void ref_nsss(int16_t g[14][12][2], int trama);
void ref_nrs(int16_t g[14][12][2], int sf, int con_nsss);
void ref_crs(int16_t g[14][12][2], int sf, int con_nsss);
void ref_npbch(int16_t g[14][12][2], const uint8_t mib[5], int trama, int rel13_5);
void ref_codificar_npdsch(const uint8_t *tb, int bytes, int nsf, int G, uint8_t *e);
void ref_aleatorizar_npdsch(int n, int trama, int sf, int rnti, int rel13_5, int sib, uint8_t *s);
void ref_mapear_npdsch(int16_t g[14][12][2], const uint8_t *s, int G, int ctrl, int sf);
void ref_codificar_dci(const uint8_t *dci, int A, uint16_t rnti, int G, uint8_t *e);
void ref_aleatorizar_dci(int G, int sf, uint8_t *e);
void ref_mapear_dci(int16_t g[14][12][2], const uint8_t *e, int G, int ctrl, int sf);
void ref_colocar(int16_t g[14][12][2], int sf, int escala, int32_t *lte);
}
#endif

namespace {

constexpr int AMP = 512;
std::mt19937_64 azar(20261220);
unsigned tirar(unsigned n) { return unsigned(azar() % n); }

struct ancho { int n_rb, fft, cp0, cp; };
constexpr ancho ANCHOS[] = {{6, 128, 10, 9}, {15, 256, 20, 18}, {25, 512, 40, 36},
                            {50, 1024, 80, 72}, {75, 1536, 120, 108}, {100, 2048, 160, 144}};
const ancho &de(int n_rb) {
  for (const auto &a : ANCHOS) if (a.n_rb == n_rb) return a;
  std::abort();
}

// Huella FNV-1a de 64 bits por grupo
struct grupo {
  std::string nombre;
  uint64_t h = 1469598103934665603ull;
  long casos = 0, distintos = 0, admitidos = 0, vacios = 0;
  void sumar(const void *p, size_t n) {
    const auto *b = static_cast<const uint8_t *>(p);
    for (size_t i = 0; i < n; i++) h = (h ^ b[i]) * 1099511628211ull;
  }
};
std::vector<grupo> grupos;
grupo *actual;
const char *solo;                      // argv[1]: un solo grupo (bajada.py los ejecuta en paralelo)
bool empezar(const char *nombre) {
  if (solo && std::strcmp(solo, nombre)) return false;
  grupos.push_back({nombre});
  actual = &grupos.back();
  uint64_t semilla = 20261220;          // cada grupo con su semilla: no depende de los demás
  for (const char *c = nombre; *c; c++) semilla = semilla * 31 + uint8_t(*c);
  azar.seed(semilla);
  return true;
}

// Registra la salida nueva y, con OAI, la compara con la de referencia
void comparar(const void *nuevo, [[maybe_unused]] const void *ref, size_t n, [[maybe_unused]] bool admitido,
              const char *caso) {
  actual->sumar(nuevo, n);
  actual->casos++;
  const auto *v = static_cast<const uint8_t *>(nuevo);
  bool vacio = true;
  for (size_t i = 0; i < n && vacio; i++) vacio = !v[i];
  actual->vacios += vacio;
#ifndef SIN_OAI
  if (!std::memcmp(nuevo, ref, n)) return;
  if (admitido) { actual->admitidos++; return; }
  if (actual->distintos++ < 5) {
    const auto *a = static_cast<const uint8_t *>(nuevo), *b = static_cast<const uint8_t *>(ref);
    size_t i = 0;
    while (a[i] == b[i]) i++;
    std::printf("DISTINTO %s %s: byte %zu de %zu (nuevo %d, OAI %d)\n", actual->nombre.c_str(), caso, i, n, a[i], b[i]);
  }
#else
  (void)caso;
#endif
}

void configurar(int pci, int modo, int n_rb, int prb, int escala) {
  const auto &a = de(n_rb);
  const nb_dl_celda_t c{pci, modo, AMP, n_rb, prb, a.fft, a.cp0, a.cp, escala, 0, 0};
  if (nb_dl_configurar(&c)) { std::printf("configuración rechazada\n"); std::exit(1); }
#ifndef SIN_OAI
  ref_configurar(pci, n_rb, prb);
  if (ref_fft() != a.fft || ref_cp0() != a.cp0 || ref_cp() != a.cp || ref_amp() != AMP) {
    std::printf("rejilla LTE distinta para %d PRB\n", n_rb);
    std::exit(1);
  }
#endif
}

struct ubicacion { int n_rb, prb; };
std::vector<ubicacion> ubicaciones() {     // todos los PRB salvo el central de los anchos impares
  std::vector<ubicacion> u;
  for (const auto &a : ANCHOS)
    for (int p = 0; p < a.n_rb; p++)
      if (!(a.n_rb % 2 && p == a.n_rb / 2)) u.push_back({a.n_rb, p});
  return u;
}
constexpr ubicacion ALGUNAS[] = {{25, 22}, {15, 2}, {50, 0}, {100, 99}, {75, 40}, {6, 5}};

[[maybe_unused]] int16_t (*g(nb_dl_prb_t &p))[12][2] { return p.re; }
char texto[160];

}  // namespace

#ifdef SIN_OAI
int main(int argc, char **argv) {
#else
extern "C" int __wrap_main(int argc, char **argv) {    // enlazado con el eNB: su main queda sin usar (--wrap=main)
#endif
  if (argc > 1) solo = argv[1];
  [[maybe_unused]] nb_dl_prb_t ref;
  nb_dl_prb_t nuevo;
  const auto todas = ubicaciones();
  static constexpr int Gs[] = {100, 150, 200, 232, 236, 304, 320};
  static constexpr int NSF[] = {1, 2, 3, 4, 5, 6, 8, 10};
  std::vector<uint8_t> e(3200), er(3200), s(3200), sr(3200);

  if (empezar("npss")) {
  for (const auto &u : todas) {
    configurar(0, 3, u.n_rb, u.prb, 2);
    std::memset(&nuevo, 0, sizeof nuevo);
    nb_dl_npss(&nuevo);
#ifndef SIN_OAI
    ref_npss(g(ref));
#endif
    std::snprintf(texto, sizeof texto, "%d PRB, PRB %d", u.n_rb, u.prb);
    comparar(&nuevo, &ref, sizeof nuevo, false, texto);
  }
  }

  if (empezar("nsss")) {
  for (int pci = 0; pci < 504; pci++) {
    configurar(pci, 3, 25, 22, 2);
    for (int trama = 0; trama < 8; trama++) {
      std::memset(&nuevo, 0, sizeof nuevo);
      nb_dl_nsss(&nuevo, trama);
#ifndef SIN_OAI
      ref_nsss(g(ref), trama);
#endif
      std::snprintf(texto, sizeof texto, "PCI %d, trama %d", pci, trama);
      comparar(&nuevo, &ref, sizeof nuevo, pci / 126 == 2 && (trama / 2) % 4 == 3, texto);   // O15
    }
  }
  }

  if (empezar("nrs")) {
  for (int pci = 0; pci < 504; pci++) {
    configurar(pci, 3, 25, 22, 2);
    for (int con_nsss = 0; con_nsss < 2; con_nsss++)
      for (int sf = 0; sf < 10; sf++) {
        std::memset(&nuevo, 0, sizeof nuevo);
        if (sf != 5 && !(con_nsss && sf == 9)) nb_dl_nrs(&nuevo, sf);
#ifndef SIN_OAI
        ref_nrs(g(ref), sf, con_nsss);
#endif
        std::snprintf(texto, sizeof texto, "PCI %d, subtrama %d", pci, sf);
        comparar(&nuevo, &ref, sizeof nuevo, false, texto);
      }
  }
  }

  if (empezar("crs")) {
  auto crs = [&](int pci, const ubicacion &u) {
    configurar(pci, 0, u.n_rb, u.prb, 2);
    for (int con_nsss = 0; con_nsss < 2; con_nsss++)
      for (int sf = 0; sf < 10; sf++) {
        std::memset(&nuevo, 0, sizeof nuevo);
        nb_dl_crs_lte(&nuevo, sf, sf == 5 || (con_nsss && sf == 9));
#ifndef SIN_OAI
        ref_crs(g(ref), sf, con_nsss);
#endif
        std::snprintf(texto, sizeof texto, "PCI %d, %d PRB, PRB %d, subtrama %d", pci, u.n_rb, u.prb, sf);
        comparar(&nuevo, &ref, sizeof nuevo, false, texto);
      }
  };
  for (int pci = 0; pci < 504; pci++)
    for (const auto &u : ALGUNAS) crs(pci, u);
  for (const auto &u : todas)
    for (int pci : {1, 5, 250, 503}) crs(pci, u);
  }

  if (empezar("npbch")) {
  for (int pci = 0; pci < 504; pci++)
    for (int rel = 0; rel < 2; rel++) {
      configurar(pci, 3, 25, 22, 2);
      for (int trama = 5; trama < 140; trama++) {   // empieza a mitad de periodo: el primer MIB aún no está
        uint8_t mib[5];
        for (auto &b : mib) b = uint8_t(azar());
        mib[4] &= 0xC0;
        std::memset(&nuevo, 0, sizeof nuevo);
        nb_dl_npbch(&nuevo, mib, trama, rel);
#ifndef SIN_OAI
        ref_npbch(g(ref), mib, trama, rel);
#endif
        std::snprintf(texto, sizeof texto, "PCI %d, rel13_5 %d, trama %d", pci, rel, trama);
        comparar(&nuevo, &ref, sizeof nuevo, false, texto);
      }
    }
  }

  if (empezar("npdsch_codificar")) {
  configurar(0, 3, 25, 22, 2);
  for (int bytes = 2; bytes <= 85; bytes++)
    for (int G : Gs)
      for (int nsf : NSF) {
        uint8_t tb[85];
        for (int i = 0; i < bytes; i++) tb[i] = uint8_t(azar());
        nb_dl_codificar_npdsch(tb, bytes, e.data(), nsf * G);
#ifndef SIN_OAI
        ref_codificar_npdsch(tb, bytes, nsf, G, er.data());
#endif
        std::snprintf(texto, sizeof texto, "%d bytes, G %d, %d subtramas", bytes, G, nsf);
        comparar(e.data(), er.data(), size_t(nsf * G), false, texto);
      }
  }

  if (empezar("npdsch_aleatorizar")) {
  for (int pci : {0, 1, 77, 255, 503}) {
    configurar(pci, 3, 25, 22, 2);
    for (int i = 0; i < 4000; i++) {
      const int bytes = 2 + int(tirar(84)), G = Gs[tirar(7)], nsf = NSF[tirar(8)], n = nsf * G;
      const int trama = int(tirar(1024)), sf = int(tirar(10)), rel = int(tirar(2)), sib = int(tirar(2));
      const int rnti = tirar(4) ? int(tirar(65536)) : 0xFFFF;
      uint8_t tb[85];
      for (int j = 0; j < bytes; j++) tb[j] = uint8_t(azar());
      nb_dl_codificar_npdsch(tb, bytes, e.data(), n);
      nb_dl_aleatorizar(e.data(), s.data(), n, nb_dl_cinit_npdsch(rnti, trama, sf, rel && sib));
#ifndef SIN_OAI
      ref_codificar_npdsch(tb, bytes, nsf, G, er.data());
      ref_aleatorizar_npdsch(n, trama, sf, rnti, rel, sib, sr.data());
#endif
      std::snprintf(texto, sizeof texto, "PCI %d, RNTI %d, trama %d, subtrama %d, rel %d, SIB %d", pci, rnti, trama, sf,
                    rel, sib);
      comparar(s.data(), sr.data(), size_t(n), false, texto);
    }
  }
  }

  if (empezar("dci")) {
  for (int pci : {0, 3, 200, 503}) {
    configurar(pci, 3, 25, 22, 2);
    for (int i = 0; i < 6000; i++) {
      const int A = tirar(2) ? 23 : 15, G = Gs[tirar(7)], sf = int(tirar(10));
      const uint16_t rnti = uint16_t(azar());
      uint8_t dci[3];
      for (auto &b : dci) b = uint8_t(azar());
      nb_dl_codificar_dci(dci, A, rnti, e.data(), G);
      nb_dl_aleatorizar(e.data(), e.data(), G, nb_dl_cinit_npdcch(sf));
      const int otra = int(tirar(10));     // OAI vuelve a aleatorizar encima cada 4 repeticiones
      nb_dl_aleatorizar(e.data(), e.data(), G, nb_dl_cinit_npdcch(otra));
#ifndef SIN_OAI
      ref_codificar_dci(dci, A, rnti, G, er.data());
      ref_aleatorizar_dci(G, sf, er.data());
      ref_aleatorizar_dci(G, otra, er.data());
#endif
      std::snprintf(texto, sizeof texto, "PCI %d, A %d, RNTI %d, G %d", pci, A, rnti, G);
      comparar(e.data(), er.data(), size_t(G), false, texto);
    }
  }
  }

  if (empezar("mapear")) {
  for (int pci = 0; pci < 504; pci++)
    for (int modo : {0, 1, 2, 3}) {
      configurar(pci, modo, 25, 22, 2);
      const int ctrl = modo >= 2 ? 0 : 3;
      for (int canal = 0; canal < 2; canal++)
        for ([[maybe_unused]] int sf : {1, 4, 8}) {
          uint8_t bits[320];
          for (auto &b : bits) b = uint8_t(azar() & 1);
          std::memset(&nuevo, 0, sizeof nuevo);
          const int usados = nb_dl_mapear(&nuevo, bits, ctrl, 0, 12);
#ifndef SIN_OAI
          if (canal) ref_mapear_dci(g(ref), bits, 320, ctrl, sf);
          else ref_mapear_npdsch(g(ref), bits, 320, ctrl, sf);
#endif
          std::snprintf(texto, sizeof texto, "PCI %d, modo %d, %s", pci, modo, canal ? "NPDCCH" : "NPDSCH");
          comparar(&nuevo, &ref, sizeof nuevo, false, texto);
          actual->sumar(&usados, sizeof usados);
        }
    }
  }

  if (empezar("colocar")) {
  std::vector<int32_t> lte(14 * 2048), lter(14 * 2048);
  for (const auto &u : todas)
    for (int escala = 0; escala < 6; escala++) {
      configurar(0, 3, u.n_rb, u.prb, escala);
      for (int sf = 0; sf < 10; sf++) {
        const int grande = int(tirar(3));       // valores pequeños, medianos o de todo el rango (saturación)
        for (auto &l : nuevo.re)
          for (auto &k : l)
            for (auto &v : k) v = int16_t(grande == 2 ? int16_t(azar()) : int(tirar(grande ? 4001 : 401)) - (grande ? 2000 : 200));
        [[maybe_unused]] nb_dl_prb_t copia = nuevo;
        const size_t n = size_t(14 * de(u.n_rb).fft);
        std::fill(lte.begin(), lte.end(), 0);
        nb_dl_colocar(&nuevo, sf, lte.data());
#ifndef SIN_OAI
        ref_colocar(g(copia), sf, escala, lter.data());
#endif
        std::snprintf(texto, sizeof texto, "%d PRB, PRB %d, escala %d, subtrama %d", u.n_rb, u.prb, escala, sf);
        comparar(lte.data(), lter.data(), n * sizeof(int32_t), false, texto);
      }
    }
  }

  long distintos = 0;
  for (const auto &x : grupos) {
    std::printf("huella %s %016llx %ld\n", x.nombre.c_str(), (unsigned long long)x.h, x.casos);
#ifndef SIN_OAI
    std::printf("  %ld casos, %ld distintos, %ld diferencias admitidas (O15), %ld vacíos\n", x.casos, x.distintos,
                x.admitidos, x.vacios);
#endif
    distintos += x.distintos;
    // Una comparación de salidas vacías no demuestra nada (como en el oráculo DL). En las NRS lo son las subtramas 5
    // y 9 con NSSS, que no las llevan
    if (!x.casos || x.vacios * 4 > x.casos) {
      std::printf("%s: %ld de %ld salidas vacías\n", x.nombre.c_str(), x.vacios, x.casos);
      return 1;
    }
#ifndef SIN_OAI
    // O15: con q = 2 y f = 3 (PCI 252..377, tramas 6 y 7) OAI manda otra NSSS: tiene que ser distinta en todos ellos
    if (x.nombre == "nsss" && x.admitidos != 126 * 2) {
      std::printf("NSSS: se esperaban 252 diferencias por O15 y hubo %ld\n", x.admitidos);
      return 1;
    }
#endif
  }
  return distintos ? 1 : 0;
}
