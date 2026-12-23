// nextGeNBIot: enlace S1, interfaz en C (nb_s1ap.h) de nb::s1ap::Enlace
#include "enlace.hpp"
#include "nas.hpp"
#include <optional>

static std::optional<nb::s1ap::Enlace> s1;

#define EXPORTA extern "C" __attribute__((visibility("default")))

EXPORTA int nb_s1ap_iniciar(const nb_s1ap_salida_t *s) {
  if (!s || !s->conectar || !s->cerrar || !s->pedir_setup || !s->servicio || !s->soltar || !s->pedir_liberacion) return -1;
  s1.emplace(*s);
  return 0;
}
EXPORTA void nb_s1ap_arrancar(void) { if (s1) s1->arrancar(); }
EXPORTA void nb_s1ap_asociado(uint16_t flujos, int64_t ahora) { if (s1) s1->asociado(flujos, ahora); }
EXPORTA void nb_s1ap_caido(int64_t ahora) { if (s1) s1->caido(ahora); }
EXPORTA void nb_s1ap_setup(int bien, int espera_ms, int64_t ahora) { if (s1) s1->setup(bien, espera_ms, ahora); }
EXPORTA int64_t nb_s1ap_reloj(int64_t ahora) { return s1 ? s1->reloj(ahora) : -1; }
EXPORTA int nb_s1ap_en_servicio(void) { return s1 && s1->en_servicio(); }
EXPORTA const nb_s1ap_conexion_t *nb_s1ap_abrir(uint32_t enb) { return s1 ? s1->abrir(enb) : nullptr; }
EXPORTA const nb_s1ap_conexion_t *nb_s1ap_del_mme(uint32_t enb, uint32_t mme) { return s1 ? s1->del_mme(enb, mme) : nullptr; }
EXPORTA const nb_s1ap_conexion_t *nb_s1ap_del_rrc(uint32_t enb) { return s1 ? s1->del_rrc(enb) : nullptr; }
EXPORTA const nb_s1ap_conexion_t *nb_s1ap_por_mme(uint32_t mme) { return s1 ? s1->por_mme(mme) : nullptr; }
EXPORTA void nb_s1ap_perdida(uint32_t enb) { if (s1) s1->perdida(enb); }
EXPORTA int nb_s1ap_cerrar(uint32_t enb, nb_s1ap_conexion_t *era) { return s1 && s1->cerrar(enb, era); }
EXPORTA void nb_s1ap_soltar(uint32_t enb) { if (s1) s1->soltar(enb); }
EXPORTA void nb_s1ap_soltar_todas(void) { if (s1) s1->soltar_todas(); }
EXPORTA int nb_s1ap_sin_info_esm(uint8_t *nas, uint32_t n) { return nas && nb::s1ap::sin_info_esm({nas, n}); }
