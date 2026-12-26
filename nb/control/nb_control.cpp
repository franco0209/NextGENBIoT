// nextGeNBIot: ver nb_control.h
#include "nb_control.h"
#include <sys/epoll.h>
#include <sys/eventfd.h>
#include <sys/signalfd.h>
#include <unistd.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <climits>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <utility>
#include <vector>
#include "../mac/cola.hpp"
#include "../rlc/rlc.hpp"
#include "codec_nb.h"
#include "codec_s1ap.h"
#include "enlace_sctp.h"
#include "nb_ajustes.h"
#include "nb_config.h"
#include "nb_mac.h"
#include "nb_registro.h"
#include "nb_rrc.h"
#include "nb_s1ap.h"

namespace {
[[noreturn]] void imposible(const char *que) {
  std::fflush(stdout);
  std::fprintf(stderr, "\n%s\nExiting execution\n", que);
  std::exit(EXIT_FAILURE);
}

// ---------------------------------------------------------------- lo que llega de la radio
struct DeRadio {
  enum { MSG3, SUBIDA, PERDIDO, INACTIVO } que;
  std::uint16_t rnti;
  std::uint32_t conexion;
  std::uint8_t causa;
  nb_rrc_identidad_t identidad;
  int n;
  std::array<std::uint8_t, nb::rlc::SUBIDA_MAX> sdu;     // lo más largo que entrega el RLC
};
// Un módem perdido que no se atendiera dejaría su conexión colgada para siempre: tienen sitio aparte, uno por módem del MAC (64)
constexpr unsigned SITIOS = 256, PARA_PERDIDOS = 64;
nb::mac::Cola<DeRadio, SITIOS> de_radio;

int timbre = -1, vigia = -1, senales = -1;
std::atomic<bool> parar;
enum Fuente : std::uint32_t { RADIO, MME, SENAL };

void despierta() {
  const std::uint64_t uno = 1;
  if (write(timbre, &uno, sizeof uno) < 0) { /* ya hay 2^64 - 1 avisos: despertará */ }
}
void vigila(int fd, Fuente f) {
  epoll_event e{};
  e.events = EPOLLIN;
  e.data.u32 = f;
  if (fd < 0 || epoll_ctl(vigia, EPOLL_CTL_ADD, fd, &e) != 0) imposible("el control del eNB no puede esperar a nadie (epoll)");
}

// ---------------------------------------------------------------- estado
void (*encender)();
std::array<std::uint8_t, 256> msg4;                      // RRCConnectionSetup-NB, igual para todos; ceros detrás
std::array<std::uint32_t, 256> conexion;                 // el número que dio el MAC a la última de cada RNTI, que son consecutivos
s1_celda_t celda;
enlace_sctp_t enlace = {-1};
bool caido;                                              // un envío ha fallado: se atiende al acabar con lo que hay entre manos
std::array<std::uint8_t, 1 << 16> llega;
std::array<std::uint8_t, S1_PDU_MAX> sale;
s1_mensaje_t mensaje;
// S1AP puede pedir que se suelte un módem mientras el RRC está a mitad de otra cosa, a veces con ese mismo módem. Se hace al
// acabar cada suceso, y así ningún núcleo se encuentra llamado desde dentro de sí mismo
std::vector<std::uint32_t> por_soltar;

std::int64_t ahora() {
  timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return std::int64_t(t.tv_sec) * 1000 + t.tv_nsec / 1000000;
}

void envia(std::uint16_t flujo, std::size_t n, const char *que) {
  if (!n) LOG_E(S1AP, "%s: no se puede codificar\n", que);
  else if (!caido && sctp_enviar(&enlace, flujo, sale.data(), n) != 0) caido = true;
}
void envia(const nb_s1ap_conexion_t &c, std::size_t n, const char *que) { envia(c.flujo, n, que); }

// ---------------------------------------------------------------- lo que pide el núcleo RRC
int rrc_enviar_nas(std::uint16_t rnti, std::uint8_t tx, nb_rrc_nas_t nas) {
  std::uint8_t sdu[NB_RRC_SDU_MAX];
  const std::size_t n = nb_codec_dl_nas(sdu, sizeof sdu, tx, nas);
  if (!n) return -1;
  LOG_I(RRC, "UE %x: NAS de bajada (%u bytes) por SRB1bis\n", rnti, nas.n);
  return nb_mac_enviar(rnti, conexion[rnti & 0xFF], sdu, int(n));
}

void rrc_enviar_liberacion(std::uint16_t rnti, std::uint8_t tx) {
  std::uint8_t sdu[32];
  const std::size_t n = nb_codec_liberacion(sdu, sizeof sdu, tx);
  if (!n) imposible("RRCConnectionRelease-NB sin codificar");   // es fijo: nada de fuera lo cambia
  LOG_I(RRC, "UE %x: RRCConnectionRelease-NB\n", rnti);
  const std::uint32_t c = conexion[rnti & 0xFF];
  if (nb_mac_enviar(rnti, c, sdu, int(n)) != 0 || nb_mac_liberar(rnti, c) != 0) LOG_E(RRC, "UE %x: el MAC no atiende sus mensajes\n", rnti);
}

// O41: S1AP numera las causas de otra forma (TS 36.413 9.2.1.3a). La gramática S1AP R10.5 no tiene mo-ExceptionData: va como
// datos, igual que los valores reservados
constexpr std::uint8_t causa_s1ap(std::uint8_t causa) {
  enum { MT_ACCESS = 2, MO_SIGNALLING = 3, MO_DATA = 4, DELAY_TOLERANT = 5 };
  switch (causa) {
  case NB_RRC_CAUSA_MT_ACCESS: return MT_ACCESS;
  case NB_RRC_CAUSA_MO_SIGNALLING: return MO_SIGNALLING;
  case NB_RRC_CAUSA_DELAY_TOLERANT: return DELAY_TOLERANT;
  default: return MO_DATA;
  }
}

void s1_inicial(const nb_rrc_inicial_t *i) {
  const bool tmsi = i->identidad.tipo == NB_RRC_ID_S_TMSI;
  LOG_I(RRC, "UE %x: conectado; causa %d, %s, NAS de %u bytes\n", i->rnti, i->causa, tmsi ? "S-TMSI" : "identidad aleatoria", i->nas.n);
  const nb_s1ap_conexion_t *c = nb_s1ap_abrir(i->s1);
  if (!c) {                                              // que no se quede conectado a nada: volverá a intentarlo
    LOG_W(S1AP, "un modem quiere entrar y no hay MME que lo atienda: se libera\n");
    por_soltar.push_back(i->s1);
    return;
  }
  std::vector<std::uint8_t> nas(i->nas.p, i->nas.p + i->nas.n);
  if (nb_s1ap_sin_info_esm(nas.data(), i->nas.n)) LOG_I(S1AP, "Attach Request: se quita la peticion de informacion ESM\n");
  s1_inicial_t m{};
  m.enb = c->enb;
  m.nas = {nas.data(), i->nas.n};
  m.causa = causa_s1ap(i->causa);
  if (tmsi) m.hay_tmsi = 1, m.mmec = i->identidad.mmec, m.m_tmsi = i->identidad.m_tmsi;
  if (const nb_rrc_mme_t &q = i->mme; q.hay) {           // lo que no dice, como en la celda
    const nb_config_t *p = nb_config();
    m.hay_gummei = 1, m.g_grupo = q.grupo, m.g_mmec = q.mmec;
    m.g_plmn = s1_plmn(q.hay_mcc ? q.mcc : p->mcc, q.hay_mnc ? q.mnc : p->mnc, q.hay_mnc ? q.mnc_cifras : p->mnc_cifras);
  }
  envia(*c, s1_cod_inicial(sale.data(), &celda, &m), "Initial UE Message");
}

// La conexión de la que habla el RRC, si el MME la conoce
const nb_s1ap_conexion_t *del_rrc(std::uint32_t s1, const char *que) {
  const nb_s1ap_conexion_t *c = nb_s1ap_del_rrc(s1);
  if (!c) LOG_W(S1AP, "%s de una conexion que el MME no tiene (eNB-UE-S1AP-ID %u): se descarta\n", que, s1);
  return c;
}

void s1_nas(std::uint32_t s1, nb_rrc_nas_t nas) {
  if (auto *c = del_rrc(s1, "NAS de subida"))
    envia(*c, s1_cod_nas(sale.data(), &celda, c->mme, c->enb, {nas.p, nas.n}), "Uplink NAS Transport");
}

void s1_nas_no_entregado(std::uint32_t s1, nb_rrc_nas_t nas) {
  LOG_W(RRC, "NAS de bajada para una conexion que no existe (eNB-UE-S1AP-ID %u)\n", s1);
  if (auto *c = del_rrc(s1, "NAS sin entregar"))
    envia(*c, s1_cod_no_entregado(sale.data(), c->mme, c->enb, {nas.p, nas.n}), "NAS Non Delivery");
}

void s1_contexto_hecho(std::uint32_t s1, const nb_rrc_portador_t *p, int n) {
  auto *c = del_rrc(s1, "Initial Context Setup Response");
  if (!c) return;
  s1_portador_t q[NB_RRC_MAX_PORTADORES]{};
  static_assert(int(NB_RRC_MAX_PORTADORES) <= int(S1_MAX_PORTADORES));
  for (int k = 0; k < n; k++) {      // S1AP obliga a dar un extremo de túnel, pero los datos van por NAS: ahí no escucha nadie
    q[k].id = p[k].id;
    q[k].teid = s1 << 4 | (p[k].id & 15);
    q[k].bits = 32;
    std::copy_n(reinterpret_cast<const std::uint8_t *>(&nb_config()->ip_s1u), 4, q[k].dir);
  }
  envia(*c, s1_cod_contexto(sale.data(), c->mme, c->enb, q, n), "Initial Context Setup Response");
}

void s1_liberado(std::uint32_t s1) {                     // si no está, la había soltado S1AP por su cuenta: el MME no espera nada
  nb_s1ap_conexion_t era;
  if (nb_s1ap_cerrar(s1, &era) && era.hay_mme) envia(era, s1_cod_liberado(sale.data(), era.mme, era.enb), "UE Context Release Complete");
}

void pide_liberar(const nb_s1ap_conexion_t &c, bool inactivo) {
  envia(c, s1_cod_pide_liberar(sale.data(), c.mme, c.enb, inactivo), "UE Context Release Request");
}

void s1_inactivo(std::uint32_t s1) {
  if (auto *c = nb_s1ap_del_rrc(s1)) return pide_liberar(*c, true);     // sigue en pie hasta que lo mande el MME
  LOG_W(S1AP, "el MME no ha contestado al primer mensaje de la conexion %u: se suelta\n", s1);
  nb_s1ap_soltar(s1);
}

// ---------------------------------------------------------------- lo que pide el núcleo S1AP
const char *mme() { return nb_config()->mme_usa_ipv4 ? nb_config()->mme_ipv4 : nb_config()->mme_ipv6; }

void conectar() {
  const nb_config_t *c = nb_config();
  const auto *ip = reinterpret_cast<const std::uint8_t *>(&c->ip_s1_mme);
  char propia[16];
  std::snprintf(propia, sizeof propia, "%d.%d.%d.%d", ip[0], ip[1], ip[2], ip[3]);
  const int r = sctp_abrir(&enlace, mme(), propia, c->sctp_entrada, c->sctp_salida);
  if (enlace.fd >= 0) vigila(enlace.fd, MME);
  if (r != 0) nb_s1ap_caido(ahora());
}

void cerrar() {
  LOG_W(S1AP, "sin MME en %s: %s. Se reintenta cada %d s\n", mme(), sctp_por_que(), NB_S1AP_REINTENTO_MS / 1000);
  if (enlace.fd >= 0) epoll_ctl(vigia, EPOLL_CTL_DEL, enlace.fd, nullptr);
  caido = false;
  sctp_cerrar(&enlace);
}

void servicio(int hay) {
  // El nombre entre paréntesis lo busca scripts/campo/sesion.sh de Narrowcast-NB: hasta leerlo no enciende el módem
  LOG_W(S1AP, "%s\n", hay ? "enlace S1 en servicio (s1ap_eNB_handle_s1_setup_response)"
                          : "se ha perdido el MME: se liberan los modems conectados");
  if (hay && encender) std::exchange(encender, nullptr)();   // con el primer MME, y ya no se apaga
}

// ---------------------------------------------------------------- del MME
void contexto(const s1_mensaje_t &q) {
  std::array<nb_rrc_portador_t, S1_MAX_PORTADORES> p{};
  for (int k = 0; k < q.n_portadores; k++) {
    const s1_portador_t &e = q.portador[k];
    p[std::size_t(k)] = {e.id, {e.nas.p, e.nas.n}};
    if (e.nas.n) LOG_N(RRC, "CP-CIoT: NAS del Initial Context Setup (%u bytes) por SRB1bis\n", e.nas.n);
  }
  nb_rrc_contexto_inicial(q.id.enb, p.data(), q.n_portadores);
}

// Con CP-CIoT no hay portadores después del primero: se contesta que no se ha creado ninguno
void portadores(const s1_mensaje_t &q, const nb_s1ap_conexion_t &c) {
  LOG_W(RRC, "E-RAB Setup Request con %d portadores: no hay portadores dedicados con CP-CIoT\n", q.n_portadores);
  std::array<std::uint8_t, S1_MAX_PORTADORES> ids{};
  for (int k = 0; k < q.n_portadores; k++) ids[std::size_t(k)] = q.portador[k].id;
  envia(c, s1_cod_portadores_no(sale.data(), c.mme, c.enb, ids.data(), q.n_portadores), "E-RAB Setup Response");
}

void libera(const s1_par_t &id) {
  if (!id.hay_enb) {
    if (auto *c = nb_s1ap_por_mme(id.mme)) por_soltar.push_back(c->enb);
    else LOG_W(S1AP, "orden de liberar una conexion que no existe (MME %u)\n", id.mme);
    return;
  }
  nb_s1ap_del_mme(id.enb, id.mme);                       // puede ser lo primero que dice de ella
  if (nb_s1ap_del_rrc(id.enb)) por_soltar.push_back(id.enb);
  else envia(0, s1_cod_liberado(sale.data(), id.mme, id.enb), "UE Context Release Complete");   // ya no existe: para el MME, liberada
}

void reinicio(const s1_mensaje_t &q) {
  LOG_W(S1AP, "Reset del MME (causa %d:%d): %d conexiones (0, todas)\n", q.causa.grupo, q.causa.valor, q.n_reinicio);
  if (q.n_reinicio == 0) nb_s1ap_soltar_todas();
  for (int k = 0; k < q.n_reinicio; k++) {
    const s1_par_t &p = q.reinicio[k];
    if (p.hay_enb) nb_s1ap_soltar(p.enb);
    else if (auto *c = p.hay_mme ? nb_s1ap_por_mme(p.mme) : nullptr) nb_s1ap_soltar(c->enb);
  }
  envia(0, s1_cod_reiniciado(sale.data(), q.reinicio, q.n_reinicio), "Reset Acknowledge");
}

// El MME llama a un módem dormido. No pasa por el RRC, que de los dormidos no guarda nada: el MAC lo emite cuando escuche
void avisa(const s1_mensaje_t &q) {
  const nb_mac_aviso_t a = {q.indice, q.mmec, q.m_tmsi};
  const bool aqui = std::any_of(q.zona, q.zona + q.n_zonas, [](const s1_zona_t &z) {
    return z.tac == celda.tac && std::equal(z.plmn.b, z.plmn.b + 3, celda.plmn.b);
  });
  if (!aqui) LOG_W(S1AP, "aviso del MME para otra zona: se ignora\n");
  else if (!nb_ajustes()->paging) LOG_W(S1AP, "el MME llama al modem %02x%08x, pero paging esta apagado (NB_IoT_ajustes)\n", a.mmec, a.m_tmsi);
  else if (nb_mac_avisar(&a) != 0) LOG_W(S1AP, "demasiados avisos del MME a la vez: se descarta uno\n");
  else LOG_I(S1AP, "el MME llama al modem %02x%08x\n", a.mmec, a.m_tmsi);
}

void del_mme(const s1_mensaje_t &q) {
  switch (q.tipo) {
  case S1_SETUP_SI:
    return nb_s1ap_setup(1, 0, ahora());
  case S1_SETUP_NO:
    LOG_W(S1AP, "el MME rechaza el S1 Setup (causa %d:%d): revisar MCC, MNC y TAC\n", q.causa.grupo, q.causa.valor);
    return nb_s1ap_setup(0, q.espera_ms, ahora());
  case S1_NAS:
  case S1_CONTEXTO:
  case S1_PORTADORES: {
    const nb_s1ap_conexion_t *c = nb_s1ap_del_mme(q.id.enb, q.id.mme);
    if (!c) {
      LOG_W(S1AP, "mensaje %d del MME para una conexion que no existe (eNB %u, MME %u)\n", q.procedimiento, q.id.enb, q.id.mme);
      if (!nb_s1ap_del_rrc(q.id.enb)) envia(0, s1_cod_error(sale.data(), q.id.mme, q.id.enb), "Error Indication");
    } else if (q.tipo == S1_NAS) {
      nb_rrc_bajada_nas(q.id.enb, {q.nas.p, q.nas.n});
    } else if (q.tipo == S1_CONTEXTO) {
      contexto(q);
    } else {
      portadores(q, *c);
    }
    return;
  }
  case S1_LIBERAR:
    return libera(q.id);
  case S1_REINICIO:
    return reinicio(q);
  case S1_ERROR:                                         // el MME no sabe seguir con ella (TS 36.413 10.6): que el modem vuelva a entrar
    LOG_W(S1AP, "Error Indication del MME (causa %d:%d), eNB-UE-S1AP-ID %u\n", q.causa.grupo, q.causa.valor, q.id.enb);
    if (q.id.hay_enb) nb_s1ap_soltar(q.id.enb);
    return;
  case S1_AVISO:
    return avisa(q);
  case S1_OTRO:
    LOG_W(S1AP, "mensaje del MME sin atender: procedimiento %d\n", q.procedimiento);
  }
}

// ---------------------------------------------------------------- el bucle
void suelta() {
  for (std::size_t k = 0; k < por_soltar.size(); k++) nb_rrc_liberar(por_soltar[k]);
  por_soltar.clear();
}

void atiende_mme() {
  std::size_t n;
  std::uint16_t flujo;
  while (enlace.fd >= 0) {
    switch (sctp_leer(&enlace, llega.data(), llega.size(), &n, &flujo)) {
    case SCTP_NADA: return;
    case SCTP_CAIDO: caido = true; return;
    case SCTP_LISTO:
      LOG_I(S1AP, "asociacion SCTP con el MME: %d flujos de salida\n", int(n));
      nb_s1ap_asociado(std::uint16_t(n), ahora());
      break;
    case SCTP_DATOS:
      if (s1_descodificar(llega.data(), n, &mensaje) == 0) del_mme(mensaje);
      else LOG_W(S1AP, "mensaje del MME de %d bytes que no se entiende (procedimiento %d)\n", int(n), mensaje.procedimiento);
      s1_soltar(&mensaje);
      suelta();
    }
  }
}

void subida(const DeRadio &m) {
  nb_rrc_ul_t ul;
  void *asn;
  if (nb_codec_ul_dcch(m.sdu.data(), std::size_t(m.n), &ul, &asn) != 0) {
    LOG_W(RRC, "UE %x: UL-DCCH-NB de %d bytes que no se descodifica\n", m.rnti, m.n);
    return;
  }
  nb_rrc_subida(m.rnti, &ul);
  nb_codec_soltar(asn);
}

void atiende_radio() {
  std::uint64_t veces;
  if (read(timbre, &veces, sizeof veces) < 0) { /* no ha sonado */ }
  de_radio.vacia([](const DeRadio &m) {
    switch (m.que) {
    case DeRadio::MSG3:
      conexion[m.rnti & 0xFF] = m.conexion;
      if (nb_rrc_peticion(m.rnti, &m.identidad, m.causa) != 0) nb_mac_liberar(m.rnti, m.conexion);   // no cabe
      break;
    case DeRadio::SUBIDA:
      subida(m);
      break;
    case DeRadio::PERDIDO:
      LOG_W(RRC, "UE %x: no contesta; se cierra la conexion\n", m.rnti);
      nb_rrc_perdido(m.rnti);
      break;
    case DeRadio::INACTIVO:
      LOG_I(RRC, "UE %x: sin datos; se pide al MME que lo duerma\n", m.rnti);
      nb_rrc_inactivo(m.rnti);
    }
    suelta();
  });
}

// Lo que toca a esta hora, y cuántos ms se puede dormir (-1, hasta que pase algo)
int pon_en_hora() {
  std::int64_t ms;
  do {                                                   // una caída programa el reintento, y un reintento puede volver a caer
    if (std::exchange(caido, false)) nb_s1ap_caido(ahora());
    ms = nb_s1ap_reloj(ahora());
    suelta();
  } while (caido || ms == 0);
  return int(std::min<std::int64_t>(ms, INT_MAX));
}

template <class F> bool de_la_radio(unsigned libres, F &&rellena) {
  const bool cabe = de_radio.mete(rellena, libres);
  despierta();
  return cabe;
}
}  // namespace

#define EXPORTA extern "C" __attribute__((visibility("default")))

EXPORTA void nb_control_abrir(void (*al_encender)(void)) {
  static constexpr nb_rrc_salida_t rrc = {
    .enviar_nas = rrc_enviar_nas, .enviar_liberacion = rrc_enviar_liberacion, .s1_inicial = s1_inicial, .s1_nas = s1_nas,
    .s1_nas_no_entregado = s1_nas_no_entregado, .s1_contexto_hecho = s1_contexto_hecho, .s1_liberado = s1_liberado,
    .s1_perdido = nb_s1ap_perdida, .s1_inactivo = s1_inactivo,
    .aviso = [](std::uint16_t rnti, const char *texto, int dato) { LOG_W(RRC, "UE %x: %s (%d)\n", rnti, texto, dato); }};
  static constexpr nb_s1ap_salida_t s1 = {
    .conectar = conectar, .cerrar = cerrar, .pedir_setup = [] { envia(0, s1_cod_setup(sale.data(), &celda), "S1 Setup Request"); },
    .servicio = servicio, .soltar = [](std::uint32_t enb) { por_soltar.push_back(enb); },
    .pedir_liberacion = [](const nb_s1ap_conexion_t *c) { pide_liberar(*c, false); }};
  const nb_config_t *c = nb_config();
  if (!nb_ajustes()->cp_ciot) imposible("cp_ciot = false ya no existe: el eNB solo lleva los datos por NAS (CP-CIoT)");
  if (c->mmes < 1) imposible("falta la direccion del MME en la configuracion");
  if (c->mmes > 1) LOG_W(S1AP, "hay %d MME configurados: solo se usa el primero\n", c->mmes);

  sigset_t atendidas;
  sigemptyset(&atendidas);
  sigaddset(&atendidas, SIGINT);
  sigaddset(&atendidas, SIGTERM);
  pthread_sigmask(SIG_BLOCK, &atendidas, nullptr);
  vigia = epoll_create1(EPOLL_CLOEXEC);
  vigila(timbre = eventfd(0, EFD_NONBLOCK | EFD_CLOEXEC), RADIO);
  vigila(senales = signalfd(-1, &atendidas, SFD_NONBLOCK | SFD_CLOEXEC), SENAL);

  encender = al_encender;
  por_soltar.reserve(NB_S1AP_MAX_CONEXIONES);
  celda = {s1_plmn(c->mcc, c->mnc, c->mnc_cifras), c->tac, c->eNB_ID & 0xFFFFF, std::uint8_t(c->drx_s1), c->eNB_name};
  if (!nb_codec_msg4(msg4.data(), msg4.size())) imposible("RRCConnectionSetup-NB sin codificar");
  if (nb_rrc_iniciar(&rrc, std::uint32_t(std::time(nullptr))) != 0 || nb_s1ap_iniciar(&s1) != 0) imposible("el control del eNB no arranca");
}

EXPORTA void nb_control_correr(void) {
  nb_s1ap_arrancar();
  while (!parar.load(std::memory_order_acquire)) {
    epoll_event e[4];
    const int n = epoll_wait(vigia, e, 4, pon_en_hora());
    for (int k = 0; k < n; k++) {
      switch (e[k].data.u32) {
      case RADIO: atiende_radio(); break;
      case MME: atiende_mme(); break;
      case SENAL: {
        signalfd_siginfo s;
        if (read(senales, &s, sizeof s) != sizeof s) break;
        LOG_N(ENB, "señal %u (%s): el eNB se para\n", s.ssi_signo, s.ssi_signo == SIGINT ? "SIGINT" : "SIGTERM");
        parar = true;
      }
      }
    }
  }
}

EXPORTA void nb_control_parar(void) {
  parar.store(true, std::memory_order_release);
  despierta();
}

EXPORTA const uint8_t *nb_control_msg3(uint16_t rnti, uint32_t numero, const uint8_t *ccch, int n) {
  nb_rrc_identidad_t id;
  std::uint8_t causa;
  if (nb_codec_msg3(ccch, std::size_t(n), &id, &causa) != 0) {
    LOG_W(RRC, "UE %x: Msg3 de %d bytes que no vale\n", rnti, n);
    return nullptr;
  }
  if (!de_la_radio(PARA_PERDIDOS, [&](DeRadio &m) { m.que = DeRadio::MSG3, m.rnti = rnti, m.conexion = numero, m.causa = causa, m.identidad = id; })) {
    LOG_E(RRC, "UE %x: el control va retrasado y no atiende a otro modem\n", rnti);
    return nullptr;                                      // sin Msg4, el módem vuelve a intentarlo
  }
  return msg4.data();
}

EXPORTA void nb_control_sube(uint16_t rnti, const uint8_t *sdu, int n) {
  if (n < 0 || n > nb::rlc::SUBIDA_MAX ||
      !de_la_radio(PARA_PERDIDOS, [&](DeRadio &m) { m.que = DeRadio::SUBIDA, m.rnti = rnti, m.n = n, std::copy_n(sdu, n, m.sdu.begin()); }))
    LOG_E(RRC, "UE %x: se pierde un mensaje de %d bytes: el control va retrasado\n", rnti, n);
}

EXPORTA void nb_control_perdido(uint16_t rnti) {
  if (!de_la_radio(0, [&](DeRadio &m) { m.que = DeRadio::PERDIDO, m.rnti = rnti; }))
    LOG_E(RRC, "UE %x: no contesta, y el control tampoco\n", rnti);
}

EXPORTA void nb_control_inactivo(uint16_t rnti) {        // si no cabe, el MAC lo repite
  de_la_radio(PARA_PERDIDOS, [&](DeRadio &m) { m.que = DeRadio::INACTIVO, m.rnti = rnti; });
}
