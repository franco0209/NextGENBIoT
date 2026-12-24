// nextGeNBIot, núcleo propio: qué manda la bajada en cada subtrama, según las órdenes del MAC (TS 36.213 16.4).
//
// Sustituye a las máquinas de estado de OAI (SIB_NB_IoT.c y NB_IoT_TX_procedure) y hace lo mismo bit a bit
// (tests/narrowcast/planificador.py), con estas diferencias:
//  - O17: el SIB1 se codifica en la primera trama de cada repetición; OAI solo lo hacía si esa trama era la 0 o la 1.
//  - Un SIB2/3, RAR, bloque de datos o MIB sin contenido no se codifica; OAI leía el puntero nulo y se caía.
//  - Una DCI con R = 0 no se manda; OAI la repetía para siempre (O19). El MAC no las pide.
//  - O16: el NPDCCH con R > 4 se aleatoriza siempre desde los bits codificados; OAI, sobre lo ya aleatorizado.
//  - O18: el NPDSCH con R > 4 y más de una subtrama se manda entero; OAI lo cortaba tras las 4 primeras.
//  - O21: la aleatorización del NPDCCH se cuenta desde el inicio del espacio de búsqueda; OAI, desde la propia DCI.
//  - O20: cada NPDSCH conserva el RNTI con el que se pidió; en OAI, una DCI de RAR nueva cambiaba el del RAR en curso.
// Los punteros de las órdenes se leen al codificar, como en OAI: el MAC puede cambiar el contenido mientras tanto.
#pragma once
#include <array>
#include <cstdint>
#include <cstring>
#include "bajada.hpp"
#include "nb_dl.h"

namespace nb::dl {

class transmisor {
 public:
  bool configurar(const nb_dl_celda_t &c) {
    if (!senales_.configurar(c)) return false;
    c_ = c;
    l_inicio_ = c.modo >= 2 ? 0 : 3;           // in-band: los 3 primeros símbolos son de LTE
    // G: dos bits por elemento libre desde l_inicio (320 standalone, 236 in-band, como las tablas de OAI)
    static const uint8_t ceros[2 * 14 * 12] = {};
    nb_dl_prb_t prueba{};
    G_ = senales_.mapear(prueba, ceros, l_inicio_, 0, 12);
    sib1_ = {};
    sib23_ = {};
    npdcch_ = {};
    for (auto &x : npdsch_) x = {};
    orden_ = 0;
    orden_en_.fill(0);
    sf_libre_.fill(0);
    configurada_ = true;
    return true;
  }
  bool configurada() const { return configurada_; }

  void sib1(const uint8_t *pdu, int tbs, int info) {
    sib1_.pdu = pdu;
    sib1_.tbs = tbs;
    sib1_.info = info;
  }
  // Sin contenido (pdu nulo) solo se olvida el contenido, como en OAI
  void sib23(const uint8_t *pdu, int tbs, int nsf) {
    if (!pdu) { sib23_.pdu = nullptr; return; }
    sib23_.pdu = pdu;
    sib23_.tbs = tbs;
    sib23_.nsf = nsf;
    sib23_.contador = uint32_t(nsf);
    sib23_.puntero = 0;
    sib23_.activo = true;
  }
  void dci(uint16_t rnti, const uint8_t *pdu, int bits, int rep, int desde_k0) {
    npdcch_.desde_k0 = desde_k0;
    npdcch_.nueva = true;
    npdcch_.rnti = rnti;
    npdcch_.bits = bits;
    npdcch_.rep = uint32_t(rep);
    npdcch_.contador = uint32_t(rep);
    npdcch_.activo = rep > 0 && pdu && bits > 0 && size_t(bits) <= 8 * npdcch_.pdu.size();
    // Una copia: puede tardar en salir, y quien la manda no tiene por qué conservarla
    if (npdcch_.activo) std::copy_n(pdu, size_t(bits + 7) / 8, npdcch_.pdu.begin());
  }
  void npdsch(int canal, uint16_t rnti, const uint8_t *pdu, int tbs, int nsf, int rep) {
    auto &x = npdsch_[size_t(canal)];
    x.rnti = rnti;
    x.pdu = pdu;
    x.tbs = tbs;
    x.nsf = nsf;
    x.rep = uint32_t(rep);
    x.contador = uint32_t(rep);
    x.contador_sf = 0;
    x.puntero = 0;
    x.activo = true;
  }
  void cancelar(int canal) { npdsch_[size_t(canal)] = {}; }

  // Arma la subtrama y la coloca en la rejilla LTE. Devuelve NB_DL_HECHO_RAR si el RAR se ha procesado en ella.
  int subtrama(int trama, int sf, const uint8_t *mib, int32_t *lte) {
    nb_dl_prb_t g;
    std::memset(&g, 0, sizeof g);
    bool libre = true, nsss = false;
    const int t = trama * 10 + sf;
    orden_en_[size_t(t)] = orden_;
    if (npdcch_.nueva) situar_npdcch(t);
    const bool con_nsss = trama % 2 == 0;
    if (sf == 5) {
      senales_.npss(g);
      libre = false;
    } else if (sf == 9 && con_nsss) {
      senales_.nsss(g, trama);
      libre = false;
      nsss = true;
    }
    if (sf == 0) {
      senales_.npbch(g, mib, trama, c_.rel13_5);   // sin MIB, el último (OAI leía el nulo y se caía)
      libre = false;
    }
    bool sib1 = false;
    if (sf == 4 && enviar_sib1(g, trama, sf)) { sib1 = true; libre = false; }
    if (sf != 0 && sf != 5 && !sib1 && !nsss && enviar_sib23(g, trama, sf)) libre = false;
    int hecho = 0;
    if (sf != 0 && sf != 5 && !nsss && libre) {
      sf_libre_[orden_ % 4] = sf;
      enviar_npdcch(g);
      if (npdsch_[NB_DL_RAR].activo) {
        hecho |= NB_DL_HECHO_RAR;
        enviar_npdsch(g, npdsch_[NB_DL_RAR], trama, sf);
      } else if (npdsch_[NB_DL_DATOS].activo) {
        enviar_npdsch(g, npdsch_[NB_DL_DATOS], trama, sf);
      }
      orden_++;
    }
    if (sf != 5 && !(con_nsss && sf == 9)) senales_.nrs(g, sf);
    if (c_.crs_lte && c_.modo < 2) senales_.crs_lte(g, sf, sf == 5 || (con_nsss && sf == 9));
    senales_.colocar(g, sf, lte);
    return hecho;
  }

  bajada &senales() { return senales_; }

 private:
  struct bloque {   // un NPDSCH codificado: e son los bits codificados, s los aleatorizados
    std::array<uint8_t, 3200> e{}, s{};
  };
  struct canal_sib1 { const uint8_t *pdu = nullptr; int tbs = 0, info = 0; bloque b; };
  struct canal_sib23 {
    const uint8_t *pdu = nullptr;
    int tbs = 0, nsf = 0;
    uint32_t contador = 0, puntero = 0;
    bool activo = false;
    bloque b;
  };
  struct canal_npdcch {
    uint16_t rnti = 0;
    std::array<uint8_t, 6> pdu{};
    int bits = 0;
    uint32_t rep = 0, contador = 0;
    int desde_k0 = 0;
    uint32_t k0 = 0;                     // orden de la primera subtrama libre del espacio de búsqueda
    bool activo = false, nueva = false;
    std::array<uint8_t, 320> e{}, s{};   // codificados y aleatorizados
  };
  struct canal_npdsch {
    uint16_t rnti = 0;
    const uint8_t *pdu = nullptr;
    int tbs = 0, nsf = 0;
    uint32_t rep = 0, contador = 0, contador_sf = 0, puntero = 0;
    bool activo = false;
    bloque b;
  };

  // TS 36.213 16.4.1.3: el SIB1 va en la subtrama 4 de tramas alternas, 16 tramas desde la de inicio, y se repite
  // 4, 8 o 16 veces en 256 tramas. Se codifica de nuevo en cada repetición.
  bool enviar_sib1(nb_dl_prb_t &g, int trama, int sf) {
    const int info = sib1_.info;
    if (info < 0 || info > 11) return false;
    const int rep = info % 3 == 0 ? 4 : info % 3 == 1 ? 8 : 16, periodo = 256 / rep;
    const int inicio = rep == 4 ? 16 * (c_.pci % 4) : rep == 8 ? 16 * (c_.pci % 2) : c_.pci % 2;
    const int t = trama % periodo;
    if (t < inicio || t >= inicio + 16 || (t - inicio) % 2) return false;
    const int n = 8 * G_;
    if (t == inicio && sib1_.pdu) {
      bajada::codificar_npdsch({sib1_.pdu, size_t(sib1_.tbs / 8)}, {sib1_.b.e.data(), size_t(n)});
      bajada::aleatorizar(sib1_.b.e.data(), sib1_.b.s.data(), n, senales_.cinit_npdsch(0xFFFF, trama, sf, c_.rel13_5));
    }
    senales_.mapear(g, &sib1_.b.s[size_t(G_ * ((trama % 16) / 2))], l_inicio_, 0, 12);
    return true;
  }

  // SIB2/3: nsf subtramas seguidas de las que quedan libres, una vez
  bool enviar_sib23(nb_dl_prb_t &g, int trama, int sf) {
    auto &x = sib23_;
    if (!x.activo) return false;
    const int n = x.nsf * G_;
    if (x.contador == uint32_t(x.nsf)) {
      if (!x.pdu) { x.activo = false; return false; }
      bajada::codificar_npdsch({x.pdu, size_t(x.tbs / 8)}, {x.b.e.data(), size_t(n)});
      bajada::aleatorizar(x.b.e.data(), x.b.s.data(), n, senales_.cinit_npdsch(0xFFFF, trama, sf, c_.rel13_5));
    }
    senales_.mapear(g, &x.b.s[size_t(G_) * x.puntero], l_inicio_, 0, 12);
    x.puntero++;
    if (--x.contador == 0) x.activo = false;
    return true;
  }

  // Las subtramas libres (sin NPBCH, NPSS, NSSS ni SIB) son las que cuentan como candidatas a NPDCCH (TS 36.213 16.6). Se
  // numeran según pasan, y la DCI nueva se sitúa respecto a la primera desde k0. Si no hay memoria de k0, empieza en la DCI.
  void situar_npdcch(int t) {
    auto &x = npdcch_;
    x.nueva = false;
    x.k0 = orden_;
    if (x.desde_k0 <= 0 || x.desde_k0 >= int(orden_en_.size())) return;
    const uint32_t k0 = orden_en_[size_t(t - x.desde_k0 + (t < x.desde_k0 ? 10240 : 0))];
    if (orden_ - k0 <= uint32_t(x.desde_k0)) x.k0 = k0;
  }

  // NPDCCH: agregación 2 (el PRB entero), R subtramas. La aleatorización se reinicia en k0 y cada 4 subtramas de NPDCCH
  // desde ahí, con la subtrama en la que se reinicia (TS 36.211 10.2.5.2), aunque esa subtrama no llevara esta DCI
  void enviar_npdcch(nb_dl_prb_t &g) {
    auto &x = npdcch_;
    if (!x.activo) return;
    if (x.contador == x.rep)
      bajada::codificar_dci({x.pdu.data(), size_t((x.bits + 7) / 8)}, x.bits, x.rnti, {x.e.data(), size_t(G_)});
    const uint32_t en_grupo = (orden_ - x.k0) % 4;
    if (en_grupo == 0 || x.contador == x.rep)
      bajada::aleatorizar(x.e.data(), x.s.data(), G_, senales_.cinit_npdcch(sf_libre_[(orden_ - en_grupo) % 4]));
    senales_.mapear(g, x.s.data(), l_inicio_, 0, 12);
    if (--x.contador == 0) x.activo = false;
  }

  // NPDSCH: cada subtrama del bloque se repite min(R, 4) veces seguidas; con R > 4 el ciclo vuelve a empezar, con
  // aleatorización nueva, hasta completar R (TS 36.211 10.2.3).
  void enviar_npdsch(nb_dl_prb_t &g, canal_npdsch &x, int trama, int sf) {
    const int n = x.nsf * G_;
    if (x.contador_sf == 0 && x.puntero == 0) {
      if (x.contador == x.rep) {
        if (!x.pdu) { x = {}; return; }
        bajada::codificar_npdsch({x.pdu, size_t(x.tbs / 8)}, {x.b.e.data(), size_t(n)});
      }
      bajada::aleatorizar(x.b.e.data(), x.b.s.data(), n, senales_.cinit_npdsch(x.rnti, trama, sf, false));
    }
    x.contador_sf++;
    senales_.mapear(g, &x.b.s[size_t(G_) * x.puntero], l_inicio_, 0, 12);
    if (x.rep > 4) {
      if (x.contador_sf == 4) {
        x.puntero++;
        x.contador_sf = 0;
        if (uint32_t(x.nsf) == x.puntero) {
          x.puntero = 0;
          if (x.contador > 4) x.contador -= 4;
          else x.activo = false;
        }
      }
    } else if (x.contador_sf == x.rep) {
      x.puntero++;
      x.contador_sf = 0;
      if (uint32_t(x.nsf) == x.puntero) x.activo = false;
    }
  }

  bajada senales_;
  nb_dl_celda_t c_{};
  int l_inicio_ = 0, G_ = 0;
  bool configurada_ = false;
  canal_sib1 sib1_;
  canal_sib23 sib23_;
  canal_npdcch npdcch_;
  std::array<canal_npdsch, 2> npdsch_;
  uint32_t orden_ = 0;                        // subtramas libres hasta ahora
  std::array<uint32_t, 10240> orden_en_{};    // orden_ al llegar a cada subtrama (trama * 10 + sf)
  std::array<int, 4> sf_libre_{};             // número de subtrama de las 4 últimas libres
};

}  // namespace nb::dl
