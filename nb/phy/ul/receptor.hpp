// nextGeNBIot: interfaz común de los receptores NPUSCH que compara el banco de subida.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace nb {

struct concesion {
  int formato = 1, tono = 0, mcs = 8, i_ru = 0, i_rep = 0, rv = 0, rnti = 0x101, pci = 0;
  bool msg3 = false;
  bool nuevo = true;        // NDI: bloque nuevo (falso = retransmisión del anterior)
  int tbs = 88;             // bits
  int qm = 2, n_ru = 1, rep = 1;
  int trama = 0, subtrama = 0;
  int subtramas() const { return (formato == 1 ? 8 * n_ru : 2) * rep; }
};

struct receptor_npusch {
  virtual ~receptor_npusch() = default;
  virtual std::string nombre() const = 0;
  virtual void empezar(const concesion &c) = 0;
  // Muestras I/Q por subtrama: 7680 (7,68 MS/s) o 1920 (1,92)
  virtual int muestras() const { return 7680; }
  // muestras() muestras I/Q de la subtrama (trama, subtrama)
  virtual void subtrama(const int16_t *iq, int trama, int sf) = 0;
  // true si hay un bloque con CRC correcto; bits = bloque sin CRC (formato 1) o {ack} (formato 2)
  virtual bool resultado(std::vector<uint8_t> &bits) = 0;
};

}  // namespace nb
