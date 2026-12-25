// nextGeNBIot: interfaz en C (nb_mac.h) del MAC propio
#include <algorithm>
#include <array>
#include <memory>
#include "cola.hpp"
#include "mac.hpp"

namespace {
constexpr std::int64_t VUELTA = 1024 * 1024 * 10;       // subtramas en las 1024 hipertramas

struct Mensaje {                                        // del RRC para un módem; sin bytes, que se suelte
  std::uint16_t rnti;
  std::uint32_t conexion;
  int n;
  std::array<std::uint8_t, nb::rlc::SDU_MAX> sdu;
};
nb::mac::Cola<Mensaje, 128> mensajes;                    // de la tarea RRC al hilo de radio, y en su orden
nb::mac::Cola<nb_mac_aviso_t, 64> avisos;                // de la tarea S1AP

std::unique_ptr<nb::mac::Mac> mac;                      // una celda
std::int64_t ahora = -1;
}  // namespace

#define EXPORTA extern "C" __attribute__((visibility("default")))

EXPORTA void nb_mac_iniciar(const nb_mac_config_t *c, const nb_mac_entorno_t *e) {
  mac = std::make_unique<nb::mac::Mac>(*c, *e);
  ahora = -1;
}
EXPORTA void nb_mac_abrir(uint32_t subtrama) {
  // El tiempo de dentro sigue contando cuando el de la radio da la vuelta
  ahora = ahora < 0 ? subtrama : ahora + ((subtrama - ahora) % VUELTA + VUELTA) % VUELTA;
  mac->abrir(ahora);
}
EXPORTA void nb_mac_preambulo(int indice, int ce, int sfn, int avance) { mac->preambulo(indice, ce, sfn, avance); }
EXPORTA void nb_mac_acceso_en_curso(void) { mac->acceso_en_curso(); }
EXPORTA void nb_mac_ack(uint16_t rnti, int ack) { mac->ack(rnti, ack); }
EXPORTA void nb_mac_bloque(uint16_t rnti, const uint8_t *b, int n) { mac->bloque(rnti, {b, std::size_t(n < 0 ? 0 : n)}); }
EXPORTA const nb_mac_orden_t *nb_mac_cerrar(void) {
  avisos.vacia([](const nb_mac_aviso_t &a) { mac->avisar(a); });
  mensajes.vacia([](const Mensaje &m) {
    if (m.n) mac->enviar(m.rnti, m.conexion, {m.sdu.data(), std::size_t(m.n)});
    else mac->liberar(m.rnti, m.conexion);
  });
  return &mac->cerrar();
}
EXPORTA int nb_mac_enviar(uint16_t rnti, uint32_t conexion, const uint8_t *sdu, int n) {
  if (n <= 0 || n > nb::rlc::SDU_MAX) return -1;
  return mensajes.mete([=](Mensaje &m) { m.rnti = rnti, m.conexion = conexion, m.n = n, std::copy_n(sdu, n, m.sdu.begin()); }) ? 0 : -1;
}
EXPORTA int nb_mac_liberar(uint16_t rnti, uint32_t conexion) {
  return mensajes.mete([=](Mensaje &m) { m.rnti = rnti, m.conexion = conexion, m.n = 0; }) ? 0 : -1;
}
EXPORTA int nb_mac_avisar(const nb_mac_aviso_t *a) { return avisos.mete([=](nb_mac_aviso_t &x) { x = *a; }) ? 0 : -1; }
EXPORTA int nb_mac_toca_comun(void) { return mac->toca_comun(); }
EXPORTA int nb_mac_espera_msg3(void) { return mac->espera_msg3(); }

EXPORTA void nb_mac_subida_medida(uint16_t rnti, float snr_db, int recibido) { if (mac) mac->medida(rnti, snr_db, recibido); }
