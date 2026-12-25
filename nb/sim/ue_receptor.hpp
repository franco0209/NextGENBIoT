// nextGeNBIot: receptor de bajada del UE simulado cuando hay canal (docs/ue-simulado.md). El de ue_bajada.hpp exige una
// señal perfecta y encuentra las DCI allí donde estén; este hace lo que un módem: busca solo su RNTI en los candidatos de
// su espacio de búsqueda (TS 36.213 16.6), suma las repeticiones antes de decodificar, suma los reenvíos de un mismo
// bloque y se queda con lo que pase el CRC.
//
// El ruido y el desvanecimiento se aplican a la rejilla ya demodulada: para ruido blanco es lo mismo que en las muestras
// y cuesta mucho menos. No se modelan la búsqueda de celda ni el error de frecuencia de la bajada: el módem ya está
// enganchado. Estima el canal con las 8 NRS de cada subtrama y nada más; un módem real puede promediar varias y oír algo
// mejor.
#pragma once
#include <random>
#include <utility>
#include "canal.hpp"
#include "ue_bajada.hpp"

namespace nb::sim {

// Dónde busca el UE su DCI: RNTI, R_max, periodo T = R_max G y desplazamiento, en subtramas. rmax 0: no busca
struct busqueda {
  uint16_t rnti = 0;
  int rmax = 0, periodo = 1, desplaza = 0;
  bool aviso = false;                                               // DCI N2, de 15 bits, con su propia tabla de repeticiones
  int bits() const { return aviso ? 15 : 23; }
  int campos() const { return aviso ? 8 : 4; }                      // valores del campo de repeticiones, el último de la DCI
  int r(uint32_t dci) const { return aviso ? r_de_aviso(int(dci & 7), rmax) : r_de_dci(int(dci & 3), rmax); }
  bool operator==(const busqueda &) const = default;
};

class receptor_con_ruido {
 public:
  using dci_completa = receptor_bajada::dci_completa;
  using bloque = receptor_bajada::bloque;

  receptor_con_ruido(const celda_dl &c, int sib1_info, const canal_ue &k)
      : demod_(c), pci_(c.pci), sib1_info_(sib1_info), ganancia_(k.doppler, k.semilla * 2 + 1), azar_(k.semilla * 2 + 1),
        por_snr_(float(std::pow(10, -k.snr_dl / 10))) {}
  void senal(double snr) { por_snr_ = float(std::pow(10, -snr / 10)); }

  // Subtrama que cuenta como de bajada NB-IoT: ni NPBCH, NPSS, NSSS y SIB1 ni las del SIB2/3, que van donde dice el SIB1
  // (periodo de 64 tramas, ventana de 160 ms, cada cuarta trama, desplazamiento de una trama)
  bool util(long abs) const {
    const int sf = int(abs % 10), trama = int(abs / 10 % 1024), si = trama % 64;
    return sf != 0 && sf != 5 && !(sf == 9 && trama % 2 == 0) && !es_sib1(abs, pci_, sib1_info_) &&
           !(si < 16 && si % 4 == 1);
  }

  // Procesa la subtrama abs. b: dónde se busca. sordo: el UE está transmitiendo. Devuelve la DCI que acabe aquí.
  std::optional<dci_completa> subtrama(long abs, const int16_t *iq, const busqueda &b, bool sordo) {
    if (!util(abs)) return std::nullopt;
    if (espera_.activa) {                                           // mientras espera un NPDSCH no mira el NPDCCH
      if (abs >= espera_.desde) recoger(abs, iq, sordo);
      return std::nullopt;
    }
    if (!b.rmax) return std::nullopt;
    const long k0 = abs - (abs - b.desplaza + b.periodo) % b.periodo;
    int n = 0, sf_grupo = int(abs % 10);                            // índice en el espacio de búsqueda
    for (long t = k0; t < abs && n < b.rmax; t++)
      if (util(t)) {
        if (n % 4 == 0) sf_grupo = int(t % 10);
        n++;
      }
    if (n >= b.rmax) return std::nullopt;
    if (n % 4 == 0) sf_grupo = int(abs % 10);
    if (!(b == b_) || k0 != k0_) {
      b_ = b;
      k0_ = k0;
      vistas_.assign(size_t(b.rmax), {});
    }
    vista &v = vistas_[size_t(n)];
    v.abs = abs;
    if (!sordo) {
      v.llr = blandos(abs, iq, &v.limpia);
      gold sec((uint32_t(sf_grupo) << 9) + uint32_t(pci_));         // se reinicia cada 4 subtramas desde k0 (36.211 10.2.5.2)
      for (size_t j = 0; j < v.llr.size(); j++) if (sec.bit()) v.llr[j] = -v.llr[j], v.limpia[j] = -v.limpia[j];
    }
    for (int campo = 0, antes = 0; campo < b.campos(); campo++) {
      const int r = b.r(uint32_t(campo));
      if (!r || r == antes || (n + 1) % r) continue;
      antes = r;
      auto d = probar(n, r, b, &vista::llr);
      if (!d) continue;
      // Con un CRC de 16 bits, de vez en cuando el ruido parece una DCI nuestra. Un módem real la obedecería; aquí se
      // descarta y se cuenta, para no confundirla con un fallo del eNB
      if (const auto l = probar(n, r, b, &vista::limpia); l && l->dci == d->dci) return d;
      inventadas_++;
    }
    return std::nullopt;
  }

  // El NPDSCH de una DCI que acabó en fin_dci (TS 36.213 16.4.1). sumar: es un reenvío del último bloque, que falló
  void esperar(uint16_t rnti, long fin_dci, int k0, int n_sf, int n_rep, int tbs, bool sumar) {
    const size_t E = size_t(n_sf * G_PRB);
    if (!sumar || espera_.rnti != rnti || espera_.tbs != tbs || acc_.size() != E) acc_.assign(E, 0.f);
    espera_ = {true, rnti, fin_dci + 5, k0, n_sf, n_rep, tbs, 0, 0, 0};
    hecho_.reset();
  }
  bool esperando() const { return espera_.activa; }

  // El primer mensaje de información del sistema (SIB2 y SIB3), de la señal limpia: el módem ya está enganchado a la celda
  std::optional<std::vector<uint8_t>> leer_si(long abs, const int16_t *iq, int tbs, int n_sf) {
    if (const int si = int(abs / 10 % 64), sf = int(abs % 10); si >= 16 || si % 4 != 1 || sf == 0 || sf == 5 || es_sib1(abs, pci_, sib1_info_)) return std::nullopt;
    if (abs % 10 == 1) si_.clear();
    const rejilla g = demod_(iq, int(abs % 10));
    float nada;
    si_.push_back({abs, llr_datos(g, estimar_canal(g, pci_, int(abs % 10)), pci_, nada)});
    if (int(si_.size()) != n_sf) return std::nullopt;
    return decodificar_npdsch(si_, n_sf, 1, tbs, 0xFFFF, true, pci_);
  }
  int inventadas() const { return inventadas_; }
  void cancelar() { espera_.activa = false; hecho_.reset(); }
  // Llamar tras cada subtrama: el bloque recién acabado, con ok si el CRC es correcto
  std::optional<bloque> npdsch() { return std::exchange(hecho_, std::nullopt); }

 private:
  struct vista {
    long abs = -1;
    llr_subtrama llr{}, limpia{};                                   // ceros si no se oyó; limpia: sin el ruido
  };
  struct pedido {
    bool activa = false;
    uint16_t rnti = 0;
    long desde = 0;
    int k0 = 0, n_sf = 0, n_rep = 0, tbs = 0, saltadas = 0, van = 0;
    long inicio = 0;
  };

  // Valores blandos de los datos de la subtrama, ya con canal. Proporcionales a |h|^2: las subtramas con más señal pesan más
  llr_subtrama blandos(long abs, const int16_t *iq, llr_subtrama *limpia = nullptr) {
    const int sf = int(abs % 10);
    rejilla g = demod_(iq, sf);
    if (float nada; limpia) *limpia = llr_datos(g, estimar_canal(g, pci_, sf), pci_, nada);
    if (const float p = std::norm(estimar_canal(g, pci_, sf)); p > 1e-3f) potencia_ = p;
    const float s = std::sqrt(potencia_ * por_snr_ / 2);
    for (size_t l = 0; l < 14; l++) {
      const cf h(ganancia_.en(double(abs) + (double(l) + .5) / 14));
      for (auto &x : g[l]) x = x * h + cf(s * normal_(azar_), s * normal_(azar_));
    }
    const cf h = std::conj(estimar_canal(g, pci_, sf)) / potencia_;
    llr_subtrama x{};
    size_t j = 0;
    for (int l = 0; l < 14; l++)
      for (int k = 0; k < 12; k++) {
        if (es_nrs(l, k, pci_)) continue;
        const cf z = g[size_t(l)][size_t(k)] * h;
        x[j++] = z.real();
        x[j++] = z.imag();
      }
    return x;
  }

  std::optional<dci_completa> probar(int n, int r, const busqueda &b, llr_subtrama vista::*cual) const {
    const int A = b.bits(), K = A + 16;
    llr_subtrama e{};
    for (int i = n + 1 - r; i <= n; i++)
      for (size_t j = 0; j < e.size(); j++) e[j] += (vistas_[size_t(i)].*cual)[j];
    int mal = 0;
    const std::vector<uint8_t> bits = decodificar_cc(e, K, mal);
    dci_completa d;
    uint32_t crc = 0;
    for (int i = 0; i < A; i++) d.dci.bits = (d.dci.bits << 1) | bits[size_t(i)];
    for (int i = A; i < K; i++) crc = (crc << 1) | bits[size_t(i)];
    d.dci.rnti = uint16_t(crc ^ crc16(std::span<const uint8_t>(bits.data(), size_t(A))));
    if (d.dci.rnti != b.rnti || b.r(d.dci.bits) != r) return std::nullopt;
    d.inicio = vistas_[size_t(n + 1 - r)].abs;
    d.fin = vistas_[size_t(n)].abs;
    d.r = r;
    return d;
  }

  // Cada subtrama del bloque se repite min(n_rep, 4) veces seguidas y, con más, el ciclo vuelve a empezar (36.211 10.2.3)
  void recoger(long abs, const int16_t *iq, bool sordo) {
    pedido &e = espera_;
    if (e.saltadas < e.k0) { e.saltadas++; return; }
    const int seguidas = std::min(4, e.n_rep), ciclo = e.n_sf * seguidas;
    if (e.van % ciclo == 0) {
      const int trama = int(abs / 10 % 1024), sf = int(abs % 10);
      gold sec((uint32_t(e.rnti) << 14) + (uint32_t(trama % 2) << 13) + (uint32_t(sf) << 9) + uint32_t(pci_));
      signo_.resize(acc_.size());
      for (auto &v : signo_) v = sec.bit() ? -1.f : 1.f;
    }
    if (e.van == 0) e.inicio = abs;
    if (!sordo) {
      const llr_subtrama x = blandos(abs, iq);
      const size_t p = size_t(e.van % ciclo / seguidas * G_PRB);
      for (size_t j = 0; j < x.size(); j++) acc_[p + j] += x[j] * signo_[p + j];
    }
    if (++e.van < e.n_sf * e.n_rep) return;
    e.activa = false;
    const int A = e.tbs, K = A + 24;
    int mal = 0;
    const std::vector<uint8_t> bits = decodificar_cc(acc_, K, mal);
    uint32_t crc = 0;
    for (int i = A; i < K; i++) crc = (crc << 1) | bits[size_t(i)];
    bloque b;
    b.ok = crc == crc24a(std::span<const uint8_t>(bits.data(), size_t(A)));
    b.inicio = e.inicio;
    b.fin = abs;
    b.rnti = e.rnti;
    if (b.ok) {
      b.tb.assign(size_t(A / 8), 0);
      for (int i = 0; i < A; i++) b.tb[size_t(i / 8)] |= uint8_t(bits[size_t(i)] << (7 - i % 8));
    }
    hecho_ = std::move(b);
  }

  demodulador demod_;
  int pci_, sib1_info_;
  desvanecimiento ganancia_;
  std::mt19937_64 azar_;
  std::normal_distribution<float> normal_;
  float por_snr_, potencia_ = 1;                                    // ruido/señal; |h|^2 de la señal limpia, según sus NRS
  busqueda b_;
  long k0_ = -1;
  std::vector<vista> vistas_;                                       // las R_max subtramas del espacio de búsqueda en curso
  pedido espera_;
  std::vector<float> acc_, signo_;
  std::vector<subtrama_dl> si_;                                     // del mensaje de SI que se está leyendo
  int inventadas_ = 0;
  std::optional<bloque> hecho_;
};

}  // namespace nb::sim
