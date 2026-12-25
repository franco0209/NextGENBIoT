// nextGeNBIot: interfaz en C (nb_mac.h) del MAC propio
#include <array>
#include <atomic>
#include <memory>
#include "mac.hpp"

namespace {
constexpr std::int64_t VUELTA = 1024 * 1024 * 10;       // subtramas en las 1024 hipertramas

std::unique_ptr<nb::mac::Mac> mac;                      // una celda
std::int64_t ahora = -1;
std::atomic<std::uint64_t> datos, libera;                // un bit por RNTI: los ponen otros hilos
std::array<nb_mac_aviso_t, 64> cola;                     // avisos, de la tarea S1AP al hilo de radio
std::atomic<unsigned> metidos, sacados;

std::uint64_t bit(std::uint16_t rnti) {
  const int i = rnti - nb::mac::RNTI0;
  return i < 0 || i >= nb::mac::MAX_RNTI ? 0 : std::uint64_t(1) << i;
}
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
  for (unsigned i = sacados.load(std::memory_order_relaxed); i != metidos.load(std::memory_order_acquire);) {
    mac->avisar(cola[i % cola.size()]);
    sacados.store(++i, std::memory_order_release);
  }
  return &mac->cerrar(datos.exchange(0), libera.exchange(0));
}
EXPORTA void nb_mac_hay_datos(uint16_t rnti) { datos |= bit(rnti); }
EXPORTA void nb_mac_liberar(uint16_t rnti) { libera |= bit(rnti); }
EXPORTA int nb_mac_avisar(const nb_mac_aviso_t *a) {
  const unsigned i = metidos.load(std::memory_order_relaxed);
  if (i - sacados.load(std::memory_order_acquire) == cola.size()) return -1;
  cola[i % cola.size()] = *a;
  metidos.store(i + 1, std::memory_order_release);
  return 0;
}
EXPORTA int nb_mac_toca_comun(void) { return mac->toca_comun(); }
EXPORTA int nb_mac_espera_msg3(void) { return mac->espera_msg3(); }

EXPORTA void nb_mac_subida_medida(uint16_t rnti, float snr_db, int recibido) { if (mac) mac->medida(rnti, snr_db, recibido); }
