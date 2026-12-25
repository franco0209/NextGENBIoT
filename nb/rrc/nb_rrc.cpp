// nextGeNBIot: conexiones RRC de NB-IoT, interfaz en C (nb_rrc.h) de nb::rrc::Conexiones
#include "conexiones.hpp"

static std::atomic<nb::rrc::Conexiones *> rrc{nullptr};

#define EXPORTA extern "C" __attribute__((visibility("default")))

EXPORTA int nb_rrc_iniciar(const nb_rrc_salida_t *s, uint32_t semilla) {
  if (!s || !s->abrir_srb || !s->enviar_nas || !s->enviar_liberacion || !s->s1_inicial || !s->s1_nas || !s->s1_nas_no_entregado ||
      !s->s1_contexto_hecho || !s->s1_liberado || !s->s1_perdido || !s->s1_inactivo || !s->crear_tuneles || !s->borrar_tuneles || !s->aviso)
    return -1;
  // La tabla anterior, si la hubo, no se destruye: otro hilo puede estar en nb_rrc_conectado. Solo pasa al arrancar
  rrc.store(new nb::rrc::Conexiones(*s, semilla), std::memory_order_release);
  return 0;
}

EXPORTA int nb_rrc_peticion(uint16_t rnti, const nb_rrc_identidad_t *id, uint8_t causa) {
  auto *r = rrc.load(std::memory_order_acquire);
  return r && id ? r->peticion(rnti, *id, causa) : -1;
}
EXPORTA int nb_rrc_subida(uint16_t rnti, const nb_rrc_ul_t *m) {
  auto *r = rrc.load(std::memory_order_acquire);
  return r && m ? r->subida(rnti, *m) : -1;
}
EXPORTA int nb_rrc_perdido(uint16_t rnti) {
  auto *r = rrc.load(std::memory_order_acquire);
  return r ? r->perdido(rnti) : -1;
}
EXPORTA int nb_rrc_inactivo(uint16_t rnti) {
  auto *r = rrc.load(std::memory_order_acquire);
  return r ? r->inactivo(rnti) : -1;
}
EXPORTA int nb_rrc_bajada_nas(uint32_t s1, nb_rrc_nas_t nas) {
  auto *r = rrc.load(std::memory_order_acquire);
  return r ? r->bajada_nas(s1, nas) : -1;
}
EXPORTA int nb_rrc_contexto_inicial(uint32_t s1, const nb_rrc_portador_t *p, int n) {
  auto *r = rrc.load(std::memory_order_acquire);
  return r && n >= 0 && (p || n == 0) ? r->contexto_inicial(s1, {p, (size_t)n}) : -1;
}
EXPORTA int nb_rrc_liberar(uint32_t s1) {
  auto *r = rrc.load(std::memory_order_acquire);
  return r ? r->liberar(s1) : -1;
}
EXPORTA int nb_rrc_conectado(uint16_t rnti) {
  const auto *r = rrc.load(std::memory_order_acquire);
  return r && r->conectado(rnti);
}
