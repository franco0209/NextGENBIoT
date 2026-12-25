// nextGeNBIot, núcleo propio: de las órdenes de bajada del MAC al transmisor (nb/phy/dl).
#pragma once
#include <array>
#include <cstdint>
#include "nb_dl.h"
#include "nb_mac.h"

namespace nb::radio {

// DCI de 23 bits (TS 36.212 6.4.3.1 y 6.4.3.2). El MAC siempre usa rv 0
inline std::array<std::uint8_t, 3> dci_n0(const nb_mac_dci_t &d, int rv = 0) {
  return {std::uint8_t(d.tono << 1 | d.recurso >> 2), std::uint8_t(d.recurso << 6 | d.retardo << 4 | d.mcs),
          std::uint8_t(rv << 7 | d.rep << 4 | d.ndi << 3 | d.dci_rep << 1)};
}
inline std::array<std::uint8_t, 3> dci_n1(const nb_mac_dci_t &d) {
  return {std::uint8_t(1 << 7 | d.retardo << 3 | d.recurso), std::uint8_t(d.mcs << 4 | d.rep),
          std::uint8_t(d.ndi << 7 | d.ack << 3 | d.dci_rep << 1)};
}
inline constexpr int BITS_DCI = 23;
// La de los avisos, de 15 bits (TS 36.212 6.4.3.3)
inline std::array<std::uint8_t, 2> dci_n2(const nb_mac_dci_t &d) {
  return {std::uint8_t(1 << 7 | d.recurso << 4 | d.mcs), std::uint8_t(d.rep << 4 | d.dci_rep << 1)};
}

// Repeticiones del NPDCCH según el campo de la DCI y Rmax (TS 36.213, tabla 16.6-1); 0 si el campo no vale
constexpr int repeticiones_dci(int campo, int rmax) {
  if (rmax >= 8) return campo < 4 ? rmax >> (3 - campo) : 0;
  return (1 << campo) <= rmax ? 1 << campo : 0;
}

inline constexpr int REPETICIONES[16] = {1, 2, 4, 8, 16, 32, 64, 128, 192, 256, 384, 512, 768, 1024, 1536, 2048};
inline constexpr int SUBTRAMAS[8] = {1, 2, 3, 4, 5, 6, 8, 10};
inline constexpr int TBS_SIB1[4] = {208, 328, 440, 680};   // TS 36.213, tabla 16.4.1.5.2-1, por schedulingInfoSIB1 / 3
inline constexpr int RMAX_MODEM = 4;                       // espacio de búsqueda de cada módem

class Ordenes {
 public:
  int rmax_acceso = 4, info_sib1 = 0;
  const std::uint8_t *mib = nullptr;   // el que emite el NPBCH

  // decir(formato, ...): una línea del registro
  template <class F>
  void aplicar(const nb_mac_bajada_t &b, F &&decir) {
    switch (b.que) {
    case NB_MAC_MIB: mib = b.pdu; break;
    case NB_MAC_SIB1: nb_dl_sib1(b.pdu, TBS_SIB1[info_sib1 / 3], info_sib1); break;
    case NB_MAC_DCI_N1: {
      const bool rar = b.rnti_tipo == 1;
      const auto x = dci_n1(b.dci);
      if (!rar) {                       // la DCI nueva corta los datos en curso
        nb_dl_npdsch_cancelar(NB_DL_DATOS);
        hubo_dci_ = true;
      }
      decir(rar ? "DCI N1 RAR PDU content:%d %d %d" : "DCI N1 PDU content:%d %d %d", x[0], x[1], x[2]);
      nb_dl_dci(b.rnti, x.data(), BITS_DCI, repeticiones_dci(b.dci.dci_rep, b.rnti_tipo > 1 ? RMAX_MODEM : rmax_acceso), b.desde_k0);
      break;
    }
    case NB_MAC_DCI_N0: {
      const auto x = dci_n0(b.dci);
      decir("DCI N0 content:%d %d %d", x[0], x[1], x[2]);
      nb_dl_dci(b.rnti, x.data(), BITS_DCI, repeticiones_dci(b.dci.dci_rep, b.rmax ? b.rmax : RMAX_MODEM), b.desde_k0);
      break;
    }
    case NB_MAC_DCI_N2: {               // campo de repeticiones: TS 36.213 tabla 16.6-2, con Rmax hasta 128
      const auto x = dci_n2(b.dci);
      hubo_dci_ = true;
      nb_dl_dci(b.rnti, x.data(), 15, 1 << b.dci.dci_rep, b.desde_k0);
      break;
    }
    case NB_MAC_DATOS:
      if (b.rnti == 0xFFFF) {           // SIB2/3: sin DCI; el campo de recurso trae las subtramas
        if (b.pdu) nb_dl_sib23(b.pdu, b.bits, b.dci.recurso);
        else nb_dl_sib23(nullptr, 0, 0);
      } else if (!npdsch(b.rnti, b.pdu, b.bits, SUBTRAMAS[b.dci.recurso & 7], REPETICIONES[b.dci.rep & 15])) {
        decir("NPDSCH de datos sin DCI previa (RNTI %x): se ignora", b.rnti);
      }
      break;
    default: break;
    }
  }

  // RAR o datos: lo dice el RNTI (el RA-RNTI es 1..256), no la última DCI (O20)
  bool npdsch(std::uint16_t rnti, const std::uint8_t *pdu, int bits, int nsf, int rep) {
    const bool rar = rnti >= 1 && rnti <= 256;
    if (!rar && !hubo_dci_) return false;
    nb_dl_npdsch(rar ? NB_DL_RAR : NB_DL_DATOS, rnti, pdu, bits, nsf, rep);
    return true;
  }

 private:
  bool hubo_dci_ = false;
};

}  // namespace nb::radio
