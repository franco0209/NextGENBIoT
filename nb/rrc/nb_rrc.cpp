// nextGeNBIot: conexiones RRC de NB-IoT, interfaz en C (nb_rrc.h) de nb::rrc::Conexiones
#include <memory>
#include "conexiones.hpp"

static std::unique_ptr<nb::rrc::Conexiones> rrc;

#define EXPORTA extern "C" __attribute__((visibility("default")))

EXPORTA int nb_rrc_iniciar(const nb_rrc_salida_t *s, uint32_t semilla) {
  if (!s || !s->enviar_nas || !s->enviar_liberacion || !s->s1_inicial || !s->s1_nas || !s->s1_nas_no_entregado ||
      !s->s1_contexto_hecho || !s->s1_liberado || !s->s1_perdido || !s->s1_inactivo || !s->aviso)
    return -1;
  rrc = std::make_unique<nb::rrc::Conexiones>(*s, semilla);
  return 0;
}

EXPORTA int nb_rrc_peticion(uint16_t rnti, const nb_rrc_identidad_t *id, uint8_t causa) {
  return rrc && id ? rrc->peticion(rnti, *id, causa) : -1;
}
EXPORTA int nb_rrc_subida(uint16_t rnti, const nb_rrc_ul_t *m) {
  return rrc && m ? rrc->subida(rnti, *m) : -1;
}
EXPORTA int nb_rrc_perdido(uint16_t rnti) {
  return rrc ? rrc->perdido(rnti) : -1;
}
EXPORTA int nb_rrc_inactivo(uint16_t rnti) {
  return rrc ? rrc->inactivo(rnti) : -1;
}
EXPORTA int nb_rrc_bajada_nas(uint32_t s1, nb_rrc_nas_t nas) {
  return rrc ? rrc->bajada_nas(s1, nas) : -1;
}
EXPORTA int nb_rrc_contexto_inicial(uint32_t s1, const nb_rrc_portador_t *p, int n) {
  return rrc && n >= 0 && (p || n == 0) ? rrc->contexto_inicial(s1, {p, (size_t)n}) : -1;
}
EXPORTA int nb_rrc_liberar(uint32_t s1) {
  return rrc ? rrc->liberar(s1) : -1;
}
EXPORTA int nb_rrc_conectado(uint16_t rnti) {
  return rrc && rrc->conectado(rnti);
}
