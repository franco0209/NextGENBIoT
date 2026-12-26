// Pruebas del control (nb/control) con los núcleos RRC y S1AP de verdad. De mentira: el socket, el ASN.1 y el MAC.
//   nb/pruebas/todas.sh control
//
// Un «mensaje» del MME es el propio s1_mensaje_t; uno del módem, un byte que dice qué es (5, Msg5; 6, Msg5 con MME; N, NAS) y detrás el NAS.
#include "nb_control.h"
#include <sys/eventfd.h>
#include <unistd.h>
#include <atomic>
#include <chrono>
#include <csignal>
#include <cstdio>
#include <cstring>
#include <deque>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
#include <vector>
#include "../rlc/rlc.hpp"
#include "codec_nb.h"
#include "codec_s1ap.h"
#include "enlace_sctp.h"
#include "nb_ajustes.h"
#include "nb_config.h"
#include "nb_mac.h"
#include "nb_registro.h"
#include "nb_rrc.h"

using namespace std::chrono_literals;
static std::mutex cerrojo;
static std::string hecho;                                // lo que ha salido hacia el MME y hacia el MAC, en orden
static std::deque<s1_mensaje_t> del_mme;
static std::atomic<int> encendidos, fallos, vistos;
static std::atomic<bool> hay_mme, se_cae, falla_enviar;
static const int fd_mme = eventfd(0, EFD_NONBLOCK);       // el socket: siempre el mismo
static bool asociado;

static void pon(const std::string &s) { std::lock_guard g(cerrojo); hecho += (hecho.empty() ? "" : " ") + s; }
static std::string s(long v) { return std::to_string(v); }
static std::string texto(const uint8_t *p, size_t n) { return {reinterpret_cast<const char *>(p), n}; }
static std::uint32_t primero;                            // el RRC empieza a numerar al azar: aquí, desde 1
static long id(std::uint32_t s1) { if (!primero) primero = s1; return long(s1 - primero) + 1; }

// ---------------------------------------------------------------- de mentira
static size_t sale(uint8_t *b, const std::string &t) { std::memcpy(b, t.data(), t.size()); return t.size(); }
nb_ajustes_t nb_ajustes_vigentes{};
extern "C" {
nb_config_t nb_config_vigente{};

int sctp_abrir(enlace_sctp_t *e, const char *, const char *propia, uint16_t, uint16_t) {
  if (!hay_mme) { pon("nadie"); return -1; }
  pon("conecta(" + std::string(propia) + ")");
  e->fd = fd_mme, asociado = false;
  const uint64_t uno = 1;
  return write(fd_mme, &uno, 8) == 8 ? 0 : -1;
}
void sctp_cerrar(enlace_sctp_t *e) { e->fd = -1; }
sctp_suceso_t sctp_leer(enlace_sctp_t *, uint8_t *b, size_t cabe, size_t *n, uint16_t *flujo) {
  uint64_t v;
  if (se_cae.exchange(false)) return SCTP_CAIDO;
  if (!std::exchange(asociado, true)) { *n = 3; return SCTP_LISTO; }
  std::lock_guard g(cerrojo);
  if (del_mme.empty()) { if (read(fd_mme, &v, 8) < 0) {} return SCTP_NADA; }
  if (sizeof(s1_mensaje_t) > cabe) std::abort();
  std::memcpy(b, &del_mme.front(), *n = sizeof(s1_mensaje_t));
  del_mme.pop_front();
  *flujo = 0;
  return SCTP_DATOS;
}
int sctp_enviar(enlace_sctp_t *, uint16_t flujo, const uint8_t *b, size_t n) {
  if (falla_enviar) return -1;
  pon("mme" + s(flujo) + ":" + texto(b, n));
  return 0;
}
const char *sctp_por_que(void) { return "prueba"; }

s1_plmn_t s1_plmn(int mcc, int mnc, int) { return {{uint8_t(mcc), uint8_t(mnc), 0}}; }
size_t s1_cod_setup(uint8_t *b, const s1_celda_t *c) { return sale(b, "setup(" + s(c->enb) + "," + s(c->tac) + ")"); }
size_t s1_cod_inicial(uint8_t *b, const s1_celda_t *, const s1_inicial_t *m) {
  return sale(b, "inicial(" + s(id(m->enb)) + "," + texto(m->nas.p, m->nas.n) + ",causa" + s(m->causa) + (m->hay_tmsi ? ",tmsi" + s(m->m_tmsi) : "") +
                     (m->hay_gummei ? ",plmn" + s(m->g_plmn.b[0]) : "") + ")");
}
size_t s1_cod_nas(uint8_t *b, const s1_celda_t *, uint32_t mme, uint32_t enb, s1_nas_t nas) { return sale(b, "nas(" + s(id(enb)) + "," + s(mme) + "," + texto(nas.p, nas.n) + ")"); }
size_t s1_cod_no_entregado(uint8_t *b, uint32_t, uint32_t enb, s1_nas_t) { return sale(b, "no_entregado(" + s(id(enb)) + ")"); }
size_t s1_cod_contexto(uint8_t *b, uint32_t mme, uint32_t enb, const s1_portador_t *p, int n) {
  return sale(b, "contexto(" + s(id(enb)) + "," + s(mme) + "," + s(n) + ",e" + s(p[0].id) + "," + s(p[0].bits) + "," + s(p[0].dir[0]) + "." + s(p[0].dir[3]) + ")");
}
size_t s1_cod_portadores_no(uint8_t *b, uint32_t, uint32_t enb, const uint8_t *ids, int n) { return sale(b, "portadores_no(" + s(id(enb)) + "," + s(n) + ",e" + s(ids[0]) + ")"); }
size_t s1_cod_pide_liberar(uint8_t *b, uint32_t, uint32_t enb, int inactivo) { return sale(b, "pide_liberar(" + s(id(enb)) + (inactivo ? ",inactivo)" : ",perdido)")); }
size_t s1_cod_liberado(uint8_t *b, uint32_t mme, uint32_t enb) { return sale(b, "liberado(" + (enb == 77 ? "77" : s(id(enb))) + "," + s(mme) + ")"); }
size_t s1_cod_reiniciado(uint8_t *b, const s1_par_t *, int n) { return sale(b, "reiniciado(" + s(n) + ")"); }
size_t s1_cod_error(uint8_t *b, uint32_t mme, uint32_t) { return sale(b, "error(" + s(mme) + ")"); }
int s1_descodificar(const uint8_t *b, size_t n, s1_mensaje_t *m) { std::memcpy(m, b, n); return m->tipo == S1_OTRO && !m->procedimiento ? -1 : 0; }
void s1_soltar(s1_mensaje_t *m) { std::memset(&m->portador, 0xEE, sizeof m->portador); }   // quien se quede un puntero lo notará

int nb_codec_msg3(const uint8_t *p, size_t n, nb_rrc_identidad_t *i, uint8_t *causa) {
  if (n != 3) return -1;
  *i = {};
  i->tipo = p[0] ? NB_RRC_ID_S_TMSI : NB_RRC_ID_ALEATORIA;
  if (p[0]) i->m_tmsi = p[1]; else i->aleatoria = p[1];
  *causa = p[2];
  return 0;
}
int nb_codec_ul_dcch(const uint8_t *p, size_t n, nb_rrc_ul_t *m, void **asn) {
  if (n < 1 || p[0] == '?') return -1;
  auto *c = new std::vector<uint8_t>(p + 1, p + n);
  *m = {};
  m->tipo = p[0] == '5' || p[0] == '6' ? NB_RRC_UL_SETUP_COMPLETE : NB_RRC_UL_NAS;
  m->nas = {c->data(), uint32_t(c->size())};
  m->mme.hay = p[0] == '6';
  *asn = c;
  return 0;
}
void nb_codec_soltar(void *asn) { delete static_cast<std::vector<uint8_t> *>(asn); }
size_t nb_codec_msg4(uint8_t *b, size_t) { return sale(b, "MSG4"); }
size_t nb_codec_dl_nas(uint8_t *b, size_t, uint8_t, nb_rrc_nas_t nas) { return sale(b, "NAS:" + texto(nas.p, nas.n)); }
size_t nb_codec_liberacion(uint8_t *b, size_t, uint8_t) { return sale(b, "ADIOS"); }

int nb_mac_enviar(uint16_t rnti, uint32_t c, const uint8_t *b, int n) { pon("ue" + s(rnti) + "#" + s(c) + ":" + texto(b, size_t(n))); return 0; }
int nb_mac_liberar(uint16_t rnti, uint32_t c) { pon("suelta(" + s(rnti) + "#" + s(c) + ")"); return 0; }
int nb_mac_avisar(const nb_mac_aviso_t *a) { pon("aviso(" + s(a->indice) + "," + s(a->m_tmsi) + ")"); return 0; }
}

// ---------------------------------------------------------------- lo que hace falta para contarlo
static void es(int linea, const std::string &e, std::chrono::milliseconds plazo = 3000ms) {
  vistos++;
  std::string x;
  for (const auto fin = std::chrono::steady_clock::now() + plazo;; std::this_thread::sleep_for(1ms)) {
    { std::lock_guard g(cerrojo); x = hecho; }
    if (x == e || x.size() > e.size() || std::chrono::steady_clock::now() > fin) break;
  }
  std::this_thread::sleep_for(3ms);                      // y que no salga nada más
  std::lock_guard g(cerrojo);
  if (hecho != e) { printf("línea %d:\n  esperado: %s\n  hecho:    %s\n", linea, e.c_str(), hecho.c_str()); fallos++; }
  hecho.clear();
}
#define ES(...) es(__LINE__, __VA_ARGS__)
#define CIERTO(c) do { vistos++; if (!(c)) { printf("línea %d: no se cumple %s\n", __LINE__, #c); fallos++; } } while (0)

static void mme(s1_mensaje_t m) {
  const uint64_t uno = 1;
  { std::lock_guard g(cerrojo); del_mme.push_back(m); }
  if (write(fd_mme, &uno, 8) < 0) std::abort();
}
static s1_mensaje_t de(s1_tipo_t t, long enb = 0, uint32_t mme_id = 0) {
  s1_mensaje_t m{};
  m.tipo = t, m.procedimiento = 1;
  m.id = {enb != 0, mme_id != 0, enb == 77 ? 77 : primero + uint32_t(enb) - 1, mme_id};
  return m;
}
static s1_nas_t nas(const char *t) { return {reinterpret_cast<const uint8_t *>(t), uint32_t(std::strlen(t))}; }
static const uint8_t *msg3(uint16_t rnti, uint32_t c, uint8_t quien, bool tmsi = false) {
  const uint8_t p[] = {tmsi, quien, NB_RRC_CAUSA_MO_DATA};
  return nb_control_msg3(rnti, c, p, sizeof p);
}
static void sube(uint16_t rnti, const std::string &t) { nb_control_sube(rnti, reinterpret_cast<const uint8_t *>(t.data()), int(t.size())); }

int main() {
  nb_ajustes_vigentes.cp_ciot = 1, nb_ajustes_vigentes.paging = 1;
  nb_config_t &c = nb_config_vigente;
  c.mmes = 1, c.mme_usa_ipv4 = 1, c.eNB_ID = 0xE00, c.tac = 7, c.mcc = 71, c.mnc = 1;
  std::strcpy(c.mme_ipv4, "10.0.0.1");
  std::memcpy(&c.ip_s1_mme, "\x0a\x00\x00\x02", 4);
  std::memcpy(&c.ip_s1u, "\x0a\x00\x00\x03", 4);
  nb_log_tope(-1, 0);                                    // los avisos aquí son esperados

  nb_control_abrir([] { encendidos++; });
  // La radio puede estar en marcha antes que el control: aquí, con la cola a rebosar
  int entran = 0;
  for (int k = 0; k < 300; k++) entran += msg3(uint16_t(1000 + k), 1, uint8_t(k)) != nullptr;
  CIERTO(entran == 192);
  sube(1000, "Nno cabe");
  for (int k = 128; k < 192; k++) nb_control_perdido(uint16_t(1000 + k));   // estos siempre tienen sitio
  std::thread hilo(nb_control_correr);

  // Sin MME se insiste a los 2 s. De los 192 módems el RRC se queda con los 32 últimos, y a ellos llega que se han perdido
  std::string e = "nadie";
  for (int k = 160; k < 192; k++) e += " ue" + s(1000 + k) + "#1:ADIOS suelta(" + s(1000 + k) + "#1)";
  hay_mme = true;
  ES(e);
  ES("conecta(10.0.0.2) mme0:setup(3584,7)");
  CIERTO(encendidos == 0);
  mme(de(S1_SETUP_SI));
  ES("");
  CIERTO(encendidos == 1);

  // Una conexión entera: Msg3, Msg5, NAS en los dos sentidos, contexto, portador de más, sin datos, y el MME la libera
  const uint8_t *m4 = msg3(1, 10, 1, true);
  CIERTO(m4 && !std::memcmp(m4, "MSG4\0", 5));
  sube(1, "5alta");
  ES("mme1:inicial(1,alta,causa4,tmsi1)");
  sube(1, "Npronto");                                    // el MME aún no ha contestado: no hay a quién dárselo
  nb_control_inactivo(1);
  ES("ue1#10:ADIOS suelta(1#10)");
  msg3(2, 11, 2); sube(2, "6alta2");
  ES("mme2:inicial(2,alta2,causa4,plmn71)");
  s1_mensaje_t m = de(S1_NAS, 2, 500); m.nas = nas("reto"); mme(m);
  ES("ue2#11:NAS:reto");
  sube(2, "Nrespuesta");
  ES("mme2:nas(2,500,respuesta)");
  m = de(S1_CONTEXTO, 2, 500); m.n_portadores = 1; m.portador[0].id = 5; m.portador[0].nas = nas("aceptado"); mme(m);
  ES("ue2#11:NAS:aceptado mme2:contexto(2,500,1,e5,32,10.3)");
  m = de(S1_PORTADORES, 2, 500); m.n_portadores = 1; m.portador[0].id = 6; m.portador[0].nas = nas("otro"); mme(m);
  ES("mme2:portadores_no(2,1,e6)");
  nb_control_inactivo(2);
  ES("mme2:pide_liberar(2,inactivo)");
  mme(de(S1_LIBERAR, 2, 500));
  ES("ue2#11:ADIOS suelta(2#11) mme2:liberado(2,500)");
  mme(de(S1_LIBERAR, 2, 500));
  ES("mme0:liberado(2,500)");
  mme(de(S1_NAS, 2, 500));
  ES("mme0:error(500)");

  // Todo seguido y sin pausas: el orden se mantiene
  msg3(3, 12, 3); sube(3, "5tres");
  m = de(S1_NAS, 3, 501);
  ES("mme1:inicial(3,tres,causa4)");
  { std::string x;
    for (int k = 0; k < 100; k++) sube(3, "Nn" + s(k));
    ES("");                                              // el MME no la ha reconocido: se descartan
    mme(m = [&] { auto q = de(S1_NAS, 3, 501); q.nas = nas("ya"); return q; }());
    ES("ue3#12:NAS:ya");
    for (int k = 0; k < 100; k++) sube(3, "Nn" + s(k)), x += (k ? " " : "") + ("mme1:nas(3,501,n" + s(k) + ")");
    ES(x); }
  { const std::string largo(nb::rlc::SUBIDA_MAX - 1, 'z');   // el mensaje más largo que da el RLC
    sube(3, "N" + largo);
    ES("mme1:nas(3,501," + largo + ")"); }
  // Lo que no se entiende se descarta y no molesta
  sube(3, "?"); mme([] { auto q = de(S1_OTRO); q.procedimiento = 0; return q; }()); mme(de(S1_OTRO));
  CIERTO(!nb_control_msg3(9, 1, nullptr, 0));
  ES("");
  // Deja de contestar: lo sabe el MME, y su orden la acaba
  nb_control_perdido(3);
  ES("ue3#12:ADIOS suelta(3#12) mme1:pide_liberar(3,perdido)");
  mme(de(S1_LIBERAR, 3, 501));
  ES("mme1:liberado(3,501)");

  // Avisos: solo los de aquí, y solo si están encendidos
  m = de(S1_AVISO); m.indice = 9, m.m_tmsi = 88, m.n_zonas = 2; m.zona[0] = {{{71, 1, 0}}, 8}; m.zona[1] = {{{71, 1, 0}}, 7}; mme(m);
  ES("aviso(9,88)");
  m.n_zonas = 1; mme(m);
  nb_ajustes_vigentes.paging = 0; ES("");

  // Reset del MME: de una y de todas
  msg3(4, 13, 4); sube(4, "5a"); msg3(5, 14, 5); sube(5, "5b"); msg3(6, 15, 6); sube(6, "5c");
  ES("mme2:inicial(4,a,causa4) mme1:inicial(5,b,causa4) mme2:inicial(6,c,causa4)");
  m = de(S1_NAS, 5, 502); m.nas = nas("x"); mme(m); ES("ue5#14:NAS:x");
  m = de(S1_REINICIO); m.n_reinicio = 1; m.reinicio[0] = {0, 1, 0, 502}; mme(m);
  ES("mme0:reiniciado(1) ue5#14:ADIOS suelta(5#14)");
  mme(de(S1_ERROR, 4));
  ES("ue4#13:ADIOS suelta(4#13)");
  mme(de(S1_REINICIO));
  ES("mme0:reiniciado(0) ue6#15:ADIOS suelta(6#15)");
  mme(de(S1_LIBERAR, 0, 999)); mme(de(S1_LIBERAR, 77, 998));
  ES("mme0:liberado(77,998)");

  // Se cae el MME con un módem dentro, mientras otro entra: los dos se sueltan, y quien llega sin MME también
  msg3(7, 16, 7); sube(7, "5g");
  ES("mme1:inicial(7,g,causa4)");
  falla_enviar = true;
  msg3(8, 17, 8); sube(8, "5h");                         // al mandar el suyo se descubre
  ES("ue7#16:ADIOS suelta(7#16) ue8#17:ADIOS suelta(8#17)");
  msg3(9, 18, 9); sube(9, "5i");
  ES("ue9#18:ADIOS suelta(9#18)");
  falla_enviar = false;
  ES("conecta(10.0.0.2) mme0:setup(3584,7)");
  mme(de(S1_SETUP_SI)); ES("");
  CIERTO(encendidos == 1);                               // la celda ya estaba encendida
  hay_mme = false; se_cae = true; mme(de(S1_OTRO));
  ES("nadie");
  nb_control_parar();
  hilo.join();
  CIERTO(encendidos == 1);

  printf("%s: %d comprobaciones, %d fallos\n", fallos ? "MAL" : "BIEN", vistos.load(), fallos.load());
  return fallos ? 1 : 0;
}
