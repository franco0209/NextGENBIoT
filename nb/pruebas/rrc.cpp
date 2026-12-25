// Pruebas del núcleo RRC (nb/rrc) sin ASN.1, colas ni radio: se le dan eventos y se comparan las acciones que pide.
//   g++ -std=c++20 -O1 -g -fsanitize=address,undefined -Wall -Wextra -Werror nb/pruebas/rrc.cpp nb/rrc/nb_rrc.cpp -o /tmp/rrc && /tmp/rrc
// Cada caso lleva el error del RRC heredado que no puede volver (O.., docs/correcciones.md).
#include "../rrc/nb_rrc.h"
#include <cstdio>
#include <cstdlib>
#include <random>
#include <set>
#include <sstream>
#include <string>
#include <vector>

static std::string hecho;      // acciones del último evento
static std::vector<std::string> avisos;
static bool nas_cabe = true;
static uint32_t teid = 100;
static nb_rrc_inicial_t ultimo;

static void pon(const std::string &s) { hecho += (hecho.empty() ? "" : " ") + s; }
static std::string t(nb_rrc_nas_t n) { return std::string((const char *)n.p, n.n); }
static std::string s(long v) { return std::to_string(v); }
// Los eNB-UE-S1AP-ID empiezan en NB_RRC_S1_MIN; aquí se cuentan desde 1
static uint32_t ID(uint32_t k) { return NB_RRC_S1_MIN - 1 + k; }
static std::string id(uint32_t v) { return s((long)v - NB_RRC_S1_MIN + 1); }

static const nb_rrc_salida_t salida = {
  .abrir_srb = [](uint16_t r) { pon("srb(" + s(r) + ")"); },
  .enviar_nas = [](uint16_t r, uint8_t tx, nb_rrc_nas_t n) { if (!nas_cabe) return -1; pon("nas(" + s(r) + "," + s(tx) + "," + t(n) + ")"); return 0; },
  .enviar_liberacion = [](uint16_t r, uint8_t tx) { pon("libera(" + s(r) + "," + s(tx) + ")"); },
  .s1_inicial = [](const nb_rrc_inicial_t *m) { ultimo = *m; pon("inicial(" + id(m->s1) + ",c" + s(m->causa) + "," +
      (m->identidad.tipo == NB_RRC_ID_S_TMSI ? "t" + s(m->identidad.m_tmsi) : "a" + s((long)m->identidad.aleatoria)) + "," + t(m->nas) + ")"); },
  .s1_nas = [](uint32_t i, nb_rrc_nas_t n) { pon("sube(" + id(i) + "," + t(n) + ")"); },
  .s1_nas_no_entregado = [](uint32_t i, nb_rrc_nas_t n) { pon("noentregado(" + id(i) + "," + t(n) + ")"); },
  .s1_contexto_hecho = [](uint32_t i, const nb_rrc_portador_t *p, int n) {
      std::string x = "contexto(" + id(i); for (int k = 0; k < n; k++) x += "," + s(p[k].id) + ":" + s(p[k].teid); pon(x + ")"); },
  .s1_liberado = [](uint32_t i) { pon("liberado(" + id(i) + ")"); },
  .s1_perdido = [](uint32_t i) { pon("perdido(" + id(i) + ")"); },
  .s1_inactivo = [](uint32_t i) { pon("inactivo(" + id(i) + ")"); },
  .crear_tuneles = [](uint16_t r, nb_rrc_portador_t *p, int n) { for (int k = 0; k < n; k++) p[k].teid = teid++; pon("crea(" + s(r) + "," + s(n) + ")"); return n; },
  .borrar_tuneles = [](uint16_t r, const uint8_t *ids, int n) { std::string x = "borra(" + s(r); for (int k = 0; k < n; k++) x += "," + s(ids[k]); pon(x + ")"); },
  .aviso = [](uint16_t, const char *x, int) { avisos.push_back(x); },
};

static int fallos = 0, vistos = 0;
static void es(int linea, const std::string &esperado) {
  vistos++;
  if (hecho != esperado) { printf("línea %d:\n  esperado: %s\n  hecho:    %s\n", linea, esperado.c_str(), hecho.c_str()); fallos++; }
  hecho.clear();
}
#define ES(x) es(__LINE__, x)
#define CIERTO(c) do { vistos++; if (!(c)) { printf("línea %d: no se cumple %s\n", __LINE__, #c); fallos++; } } while (0)

static nb_rrc_nas_t nas(const char *x) { return {(const uint8_t *)x, (uint32_t)std::char_traits<char>::length(x)}; }
static nb_rrc_identidad_t azar(uint64_t v) { return {NB_RRC_ID_ALEATORIA, v, 0, 0}; }
static nb_rrc_identidad_t tmsi(uint32_t v) { return {NB_RRC_ID_S_TMSI, 0, 1, v}; }
static int msg3(uint16_t r, nb_rrc_identidad_t id, uint8_t causa = 1) { return nb_rrc_peticion(r, &id, causa); }
static int sube(uint16_t r, nb_rrc_tipo_ul_t tipo, const char *x = "") { nb_rrc_ul_t m{tipo, 0, nas(x), {}}; return nb_rrc_subida(r, &m); }
static nb_rrc_portador_t portador(uint8_t id, const char *x = "") { nb_rrc_portador_t p{}; p.id = id; p.teid = 7; p.nas = nas(x); return p; }
static void nuevo() { nb_rrc_iniciar(&salida, NB_RRC_S1_MIN - 1); hecho.clear(); avisos.clear(); nas_cabe = true; teid = 100; }

int main() {
  CIERTO(nb_rrc_peticion(1, nullptr, 0) == -1 && !nb_rrc_conectado(1));   // sin iniciar
  nb_rrc_salida_t coja = salida; coja.aviso = nullptr;
  CIERTO(nb_rrc_iniciar(&coja, 0) == -1);

  // Recorrido completo
  nuevo();
  msg3(10, azar(5));                                     ES("srb(10)");
  CIERTO(!nb_rrc_conectado(10));
  sube(10, NB_RRC_UL_SETUP_COMPLETE, "attach");          ES("inicial(1,c1,a5,attach)");
  CIERTO(nb_rrc_conectado(10) && !nb_rrc_conectado(11));
  nb_rrc_bajada_nas(ID(1), nas("auth"));                 ES("nas(10,2,auth)");
  sube(10, NB_RRC_UL_NAS, "res");                        ES("sube(1,res)");
  nb_rrc_bajada_nas(ID(1), nas("acepta"));               ES("nas(10,0,acepta)");
  nb_rrc_liberar(ID(1));                                 ES("libera(10,1) liberado(1)");
  CIERTO(!nb_rrc_conectado(10));

  // El MME libera sin haber mandado antes ningún otro mensaje: el módem se entera
  msg3(10, azar(5)); sube(10, NB_RRC_UL_SETUP_COMPLETE, "x"); hecho.clear();
  nb_rrc_liberar(ID(2));                                 CIERTO(hecho.starts_with("libera(10,") && hecho.ends_with(" liberado(2)")); hecho.clear();

  // O28 y O42: la segunda conexión, con el mismo RNTI, no lleva nada de la primera
  nuevo();
  msg3(10, azar(5)); sube(10, NB_RRC_UL_SETUP_COMPLETE, "a"); nb_rrc_liberar(ID(1)); hecho.clear();
  msg3(10, tmsi(77), 2);                                 ES("srb(10)");
  sube(10, NB_RRC_UL_SETUP_COMPLETE, "sr");              ES("inicial(2,c2,t77,sr)");
  CIERTO(nb_rrc_bajada_nas(ID(1), nas("tarde")) == -1);  ES("noentregado(1,tarde)");
  CIERTO(nb_rrc_liberar(ID(1)) == -1);                   ES("liberado(1)");
  CIERTO(nb_rrc_conectado(10));
  sube(10, NB_RRC_UL_NAS, "dato");                       ES("sube(2,dato)");

  // O28 y O37: vuelve a acceder estando conectado, sin que el MME haya liberado la anterior. Se le avisa
  msg3(10, azar(6));                                     ES("perdido(2) srb(10)");
  CIERTO(nb_rrc_bajada_nas(ID(2), nas("viejo")) == -1);  ES("noentregado(2,viejo)");
  sube(10, NB_RRC_UL_SETUP_COMPLETE, "otra");            ES("inicial(3,c1,a6,otra)");
  CIERTO(nb_rrc_liberar(ID(2)) == -1);                   ES("liberado(2)");
  CIERTO(nb_rrc_conectado(10));

  // O43: cada mensaje, solo cuando toca
  CIERTO(sube(10, NB_RRC_UL_SETUP_COMPLETE, "doble") == -1);  ES("");
  CIERTO(sube(10, NB_RRC_UL_OTRO) == -1);                     ES("");
  CIERTO(sube(99, NB_RRC_UL_NAS, "nadie") == -1);             ES("");
  nuevo();
  msg3(10, azar(5));                                          ES("srb(10)");
  CIERTO(sube(10, NB_RRC_UL_NAS, "antes") == -1);             ES("");
  CIERTO(sube(10, NB_RRC_UL_OTRO) == -1);                     ES("");
  sube(10, NB_RRC_UL_SETUP_COMPLETE, "a");                    ES("inicial(1,c1,a5,a)");

  // Initial Context Setup y O40: los túneles se borran con su conexión, y solo los suyos
  const nb_rrc_portador_t p[2] = {portador(5, "acepta"), portador(6)};
  nb_rrc_contexto_inicial(ID(1), p, 2);                  ES("crea(10,2) nas(10,2,acepta) contexto(1,5:100,6:101)");
  nb_rrc_contexto_inicial(ID(1), p, 1);                  ES("borra(10,6) crea(10,1) nas(10,0,acepta) contexto(1,5:102)");
  nb_rrc_liberar(ID(1));                                 ES("libera(10,1) borra(10,5) liberado(1)");
  msg3(10, azar(5)); sube(10, NB_RRC_UL_SETUP_COMPLETE, "b"); hecho.clear();
  nb_rrc_contexto_inicial(ID(2), p, 1);                  ES("crea(10,1) nas(10,0,acepta) contexto(2,5:103)");
  msg3(10, azar(5));                                     ES("borra(10,5) perdido(2) srb(10)");
  CIERTO(nb_rrc_contexto_inicial(ID(2), p, 1) == -1);    ES("");
  sube(10, NB_RRC_UL_SETUP_COMPLETE, "c"); hecho.clear();
  nb_rrc_contexto_inicial(ID(3), nullptr, 0);            ES("contexto(3)");
  nb_rrc_portador_t muchos[NB_RRC_MAX_PORTADORES + 3];
  for (int k = 0; k < NB_RRC_MAX_PORTADORES + 3; k++) muchos[k] = portador((uint8_t)k);
  nb_rrc_contexto_inicial(ID(3), muchos, NB_RRC_MAX_PORTADORES + 3);
  CIERTO(hecho.starts_with("crea(10,8) contexto(3,0:"));  hecho.clear();

  // O30 y O39: un NAS que no se puede mandar no estropea la conexión
  nas_cabe = false; avisos.clear();
  CIERTO(nb_rrc_bajada_nas(ID(3), nas("enorme")) == -1); ES("");
  CIERTO(avisos.size() == 1);
  nas_cabe = true;
  CIERTO(nb_rrc_bajada_nas(ID(3), nas("x")) == 0);       CIERTO(hecho.starts_with("nas(10,")); hecho.clear();

  // La misma identidad con otro RNTI se queda con la conexión
  nuevo();
  msg3(10, tmsi(1)); sube(10, NB_RRC_UL_SETUP_COMPLETE, "a"); nb_rrc_contexto_inicial(ID(1), p, 1); hecho.clear();
  msg3(20, tmsi(1));                                     ES("borra(10,5) perdido(1) srb(20)");
  CIERTO(!nb_rrc_conectado(10));

  // Sin datos: se dice y la conexión sigue, hasta que el MME la libere
  nuevo();
  CIERTO(nb_rrc_inactivo(10) == -1);                     ES("");
  msg3(10, azar(5)); hecho.clear();
  CIERTO(nb_rrc_inactivo(10) == -1);                     ES("");
  sube(10, NB_RRC_UL_SETUP_COMPLETE, "a"); hecho.clear();
  CIERTO(nb_rrc_inactivo(10) == 0);                      ES("inactivo(1)");
  sube(10, NB_RRC_UL_NAS, "dato");                       ES("sube(1,dato)");
  nb_rrc_liberar(ID(1));                                 ES("libera(10,2) liberado(1)");

  // El módem desaparece: se cierra y se avisa al MME, si es que llegó a saber de él
  nuevo();
  CIERTO(nb_rrc_perdido(10) == -1);                      ES("");
  msg3(10, azar(5));                                     ES("srb(10)");
  nb_rrc_perdido(10);                                    ES("libera(10,2)");
  msg3(10, azar(5)); sube(10, NB_RRC_UL_SETUP_COMPLETE, "a"); hecho.clear();
  nb_rrc_perdido(10);                                    ES("libera(10,1) perdido(1)");
  CIERTO(!nb_rrc_conectado(10) && nb_rrc_liberar(ID(1)) == -1);  ES("liberado(1)");

  // Tabla llena: sale quien no mandó el Msg5; si todas están conectadas, no entra nadie
  nuevo();
  for (uint16_t r = 1; r <= NB_RRC_MAX_UE; r++) { msg3(r, azar(r)); if (r != 7) sube(r, NB_RRC_UL_SETUP_COMPLETE, ""); }
  hecho.clear();
  CIERTO(msg3(100, azar(100)) == 0);                     ES("srb(100)");
  sube(100, NB_RRC_UL_SETUP_COMPLETE, ""); hecho.clear();
  CIERTO(msg3(101, azar(101)) == -1);                    ES("");
  CIERTO(sube(7, NB_RRC_UL_SETUP_COMPLETE, "") == -1 && nb_rrc_conectado(1));   hecho.clear();

  // Los eNB-UE-S1AP-ID dan la vuelta sin bajar del mínimo
  nb_rrc_iniciar(&salida, 0xFFFFFE);
  msg3(1, azar(1)); sube(1, NB_RRC_UL_SETUP_COMPLETE, ""); CIERTO(ultimo.s1 == 0xFFFFFF);
  msg3(2, azar(2)); sube(2, NB_RRC_UL_SETUP_COMPLETE, ""); CIERTO(ultimo.s1 == NB_RRC_S1_MIN);
  hecho.clear();

  // Eventos al azar: ni accesos fuera de sitio (con -fsanitize) ni túneles que se crean o borran sin par
  nuevo();
  std::mt19937 g(1);
  auto n = [&](int m) { return (int)(g() % (unsigned)m); };
  std::set<std::pair<int, int>> vivos;
  long creados = 0, sueltos = 0;
  auto cuenta = [&] {
    std::istringstream f(hecho);
    for (std::string x; f >> x;) {
      const bool crea = x.starts_with("crea("), borra = x.starts_with("borra(");
      if (!crea && !borra) continue;
      const int r = atoi(x.c_str() + x.find('(') + 1);
      size_t q = x.find(',');
      if (crea) for (int k = 0, m = atoi(x.c_str() + q + 1); k < m; k++) { vivos.insert({r, p[k].id}); creados++; }
      else for (; q != std::string::npos; q = x.find(',', q + 1)) sueltos += !vivos.erase({r, atoi(x.c_str() + q + 1)});
    }
    hecho.clear();
  };
  for (int k = 0; k < 300000; k++) {
    const uint16_t r = (uint16_t)(1 + n(40));
    switch (n(6)) {
      case 0: msg3(r, n(2) ? azar((uint64_t)n(50)) : tmsi((uint32_t)n(50)), (uint8_t)n(8)); break;
      case 1: case 2: sube(r, (nb_rrc_tipo_ul_t)n(3), "n"); break;
      case 3: nb_rrc_bajada_nas(ultimo.s1 - (uint32_t)n(60), nas("d")); break;
      case 4: nb_rrc_contexto_inicial(ultimo.s1 - (uint32_t)n(60), p, n(3)); break;
      case 5: if (n(4)) { nb_rrc_liberar(ultimo.s1 - (uint32_t)n(60)); break; } [[fallthrough]];
      default: nb_rrc_perdido(r);
    }
    if (n(20) == 0) nb_rrc_inactivo(r);
    cuenta();
  }
  for (uint16_t r = 1; r <= 40; r++) { nb_rrc_perdido(r); cuenta(); }
  CIERTO(creados > 1000 && vivos.empty() && sueltos == 0);

  printf("rrc.cpp: %d comprobaciones, %d fallos (%ld túneles)\n", vistos, fallos, creados);
  return fallos != 0;
}
