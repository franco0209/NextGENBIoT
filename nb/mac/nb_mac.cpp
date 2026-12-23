// nextGeNBIot: interfaz en C (nb_mac.h) del MAC propio
#include "subida.hpp"

static nb::mac::Senal senal;   // un solo módem, como el resto del MAC heredado

#define EXPORTA extern "C" __attribute__((visibility("default")))

EXPORTA void nb_mac_subida_medida(float snr_db, int recibido) { senal.medida(snr_db, recibido); }
EXPORTA void nb_mac_subida_olvidar(void) { senal.olvidar(); }
EXPORTA nb_mac_concesion_t nb_mac_subida_concesion(int bytes) { return nb::mac::concesion(bytes, senal.snr()); }
