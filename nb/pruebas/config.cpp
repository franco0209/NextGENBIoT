/* Pruebas del lector de configuración (nb/config) sobre la plantilla de campo.
     gcc -c enb/common/utils/nb_ajustes.c -o /tmp/ajustes.o
     g++ -std=c++20 -O1 -g -fsanitize=address,undefined -Wall -Wextra -Werror -Ienb/common/utils nb/pruebas/config.cpp
         nb/config/nb_config.cpp /tmp/ajustes.o -lconfig -o /tmp/config
     ASAN_OPTIONS=detect_leaks=0 /tmp/config config/enb.fix21.conf.tmpl
*/
#include "../config/nb_config.h"

#include <arpa/inet.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <regex>
#include <sstream>
#include <string>
#include <vector>

using std::string;

static int fallos = 0, vistos = 0;
#define IGUAL(esperado, hecho) igual(__LINE__, #hecho, (long long)(esperado), (long long)(hecho))
static void igual(int linea, const char *que, long long e, long long h) {
  vistos++;
  if (e != h) { printf("línea %d: %s es %lld y se esperaba %lld\n", linea, que, h, e); fallos++; }
}

static string base;   // la plantilla con los marcadores rellenos
static nb_ajustes_t fabrica;

struct Leido {
  int estado;
  nb_config_t c;
  nb_ajustes_t a;
  string error;
};
static Leido leer(const string &texto) {
  Leido l = {};
  l.a = fabrica;
  char error[600] = "";
  l.estado = nb_config_leer_texto(texto.c_str(), &l.c, &l.a, error, sizeof error);
  l.error = error;
  return l;
}

// El texto con la primera asignación de la clave cambiada (se respetan las comillas que hubiera)
static string pon(const string &texto, const string &clave, const string &valor) {
  const std::regex patron("(\n[ \t]*" + clave + "[ \t]*=[ \t]*)(\"[^\"]*\"|[^;#\\s]+)");
  std::smatch m;
  if (!std::regex_search(texto, m, patron)) { printf("la plantilla no tiene %s\n", clave.c_str()); exit(2); }
  const string nuevo = m[2].str()[0] == '"' ? "\"" + valor + "\"" : valor;
  return m.prefix().str() + m[1].str() + nuevo + m.suffix().str();
}
static string cambia(const string &texto, const string &viejo, const string &nuevo) {
  const size_t i = texto.find(viejo);
  if (i == string::npos) { printf("la plantilla no contiene %s\n", viejo.c_str()); exit(2); }
  return texto.substr(0, i) + nuevo + texto.substr(i + viejo.size());
}

static void vale(int linea, const Leido &l) {
  vistos++;
  if (l.estado) { printf("línea %d: se rechazó: %s\n", linea, l.error.c_str()); fallos++; }
}
#define VALE(l) vale(__LINE__, l)
// El arranque se detiene y la frase nombra lo que hay que corregir
static void rechaza(int linea, const string &texto, const string &frase) {
  const Leido l = leer(texto);
  vistos++;
  if (l.estado != -1 || l.error.find(frase) == string::npos) {
    printf("línea %d: se esperaba «%s» y fue %s\n", linea, frase.c_str(), l.estado ? l.error.c_str() : "aceptado");
    fallos++;
  }
}
#define RECHAZA(t, f) rechaza(__LINE__, t, f)

// Cada valor de la lista de una clave queda como su posición en el ASN.1
template <class F>
static void lista(const char *clave, const std::vector<string> &valores, F campo) {
  for (size_t i = 0; i < valores.size(); i++) {
    const Leido l = leer(pon(base, clave, valores[i]));
    vistos++;
    if (l.estado) { printf("%s = %s: %s\n", clave, valores[i].c_str(), l.error.c_str()); fallos++; continue; }
    if ((size_t)campo(l.c) != i) { printf("%s = %s queda como %d y se esperaba %zu\n", clave, valores[i].c_str(), campo(l.c), i); fallos++; }
  }
}
#define LISTA(clave, campo, ...) lista(clave, {__VA_ARGS__}, [](const nb_config_t &c) { return (int)c.campo; })

static void el_conf_de_campo() {
  const Leido l = leer(base);
  VALE(l);
  const nb_config_t &c = l.c;
  IGUAL(0xe00, c.eNB_ID); IGUAL(0, c.celda_domestica); IGUAL(1, c.tac); IGUAL(999, c.mcc); IGUAL(70, c.mnc); IGUAL(2, c.mnc_cifras);
  IGUAL(0, strcmp(c.eNB_name, "Narrowcast-NB-eNB"));
  IGUAL(8, c.eutra_band); IGUAL(929992500, c.downlink_frequency); IGUAL(-45000000, c.uplink_frequency_offset);
  IGUAL(25, c.N_RB_DL); IGUAL(0, c.Nid_cell); IGUAL(0, c.tx_gain); IGUAL(120, c.rx_gain);
  IGUAL(1, c.nb_antennas_tx); IGUAL(1, c.nb_antennas_rx); IGUAL(1, c.nb_antenna_ports); IGUAL(0, c.reloj_de_otro);
  IGUAL(1, c.mmes); IGUAL(0, strcmp(c.mme_ipv4, "127.0.0.2")); IGUAL(1, c.mme_usa_ipv4); IGUAL(0, c.mme_usa_ipv6);
  IGUAL(2, c.sctp_entrada); IGUAL(2, c.sctp_salida); IGUAL(inet_addr("127.0.0.1"), c.ip_s1_mme);
  IGUAL(inet_addr("127.0.0.1"), c.ip_s1u); IGUAL(2152, c.puerto_s1u); IGUAL(2, c.drx_s1);
  IGUAL(54, c.srb1.t_poll_retransmit); IGUAL(7, c.srb1.t_reordering); IGUAL(0, c.srb1.t_status_prohibit);
  IGUAL(0, c.srb1.poll_pdu); IGUAL(14, c.srb1.poll_byte); IGUAL(3, c.srb1.max_retx_threshold);
  const auto &s = c.sib;
  IGUAL(0, s.rach_raResponseWindowSize); IGUAL(3, s.rach_macContentionResolutionTimer); IGUAL(1, s.rach_powerRampingStep);
  IGUAL(10, s.rach_preambleInitialReceivedTargetPower); IGUAL(6, s.rach_preambleTransMax_CE); IGUAL(0, s.bcch_modificationPeriodCoeff);
  IGUAL(1, s.pcch_defaultPagingCycle); IGUAL(4, s.nprach_Periodicity); IGUAL(0, s.nprach_StartTime); IGUAL(0, s.nprach_SubcarrierOffset);
  IGUAL(0, s.nprach_NumSubcarriers); IGUAL(3, s.nprach_SubcarrierMSG3_RangeStart); IGUAL(6, s.maxNumPreambleAttemptCE);
  IGUAL(4, s.npdcch_NumRepetitions_RA); IGUAL(4, s.npdcch_StartSF_CSS_RA); IGUAL(0, s.npdcch_Offset_RA);
  IGUAL(-82, s.npusch_p0_Nominal); IGUAL(7, s.npusch_alpha); IGUAL(6, s.deltaPreambleMsg3);
  IGUAL(5, s.t300); IGUAL(0, s.t301); IGUAL(3, s.t310); IGUAL(3, s.t311); IGUAL(7, s.n310); IGUAL(0, s.n311);
  for (int i = 0; i < NB_REGISTROS; i++) { IGUAL(6, c.nivel[i]); IGUAL(i == NB_REG_MAC ? 0x35 : 0x15, c.detalle[i]); }
  IGUAL(1, c.claves_sin_efecto > 50);
  IGUAL(0, memcmp(&l.a, &fabrica, sizeof fabrica));
  VALE(leer(pon(base, "N_RB_DL", "6")));
  const Leido dos = leer(pon(base, "preference", "no"));
  IGUAL(1, dos.c.mme_usa_ipv4); IGUAL(1, dos.c.mme_usa_ipv6);
}

static void las_listas() {
  LISTA("rach_raResponseWindowSize_NB", sib.rach_raResponseWindowSize, "2", "3", "4", "5", "6", "7", "8", "10");
  LISTA("rach_macContentionResolutionTimer_NB", sib.rach_macContentionResolutionTimer, "1", "2", "3", "4", "8", "16", "32", "64");
  LISTA("rach_powerRampingStep_NB", sib.rach_powerRampingStep, "0", "2", "4", "6");
  LISTA("rach_preambleInitialReceivedTargetPower_NB", sib.rach_preambleInitialReceivedTargetPower, "-120", "-118", "-116", "-114",
        "-112", "-110", "-108", "-106", "-104", "-102", "-100", "-98", "-96", "-94", "-92", "-90");
  LISTA("rach_preambleTransMax_CE_NB", sib.rach_preambleTransMax_CE, "3", "4", "5", "6", "7", "8", "10", "20", "50", "100", "200");
  LISTA("bcch_modificationPeriodCoeff_NB", sib.bcch_modificationPeriodCoeff, "16", "32", "64", "128");
  LISTA("pcch_defaultPagingCycle_NB", sib.pcch_defaultPagingCycle, "128", "256", "512", "1024");
  LISTA("pcch_default_PagingCycle", drx_s1, "32", "64", "128", "256");
  LISTA("nprach_CP_Length", sib.nprach_CP_Length, "0", "1");
  LISTA("nprach_Periodicity", sib.nprach_Periodicity, "40", "80", "160", "240", "320", "640", "1280", "2560");
  LISTA("nprach_StartTime", sib.nprach_StartTime, "8", "16", "32", "64", "128", "256", "512", "1024");
  LISTA("nprach_SubcarrierOffset", sib.nprach_SubcarrierOffset, "0", "12", "24", "36", "2", "18", "34");
  LISTA("nprach_NumSubcarriers", sib.nprach_NumSubcarriers, "12", "24", "36", "48");
  LISTA("nprach_SubcarrierMSG3_RangeStart", sib.nprach_SubcarrierMSG3_RangeStart, "zero", "oneThird", "twoThird", "one");
  LISTA("maxNumPreambleAttemptCE_NB", sib.maxNumPreambleAttemptCE, "3", "4", "5", "6", "7", "8", "10");
  LISTA("npdcch_NumRepetitions_RA", sib.npdcch_NumRepetitions_RA, "1", "2", "4", "8", "16", "32", "64", "128", "256", "512", "1024",
        "2048");
  LISTA("npdcch_StartSF_CSS_RA", sib.npdcch_StartSF_CSS_RA, "1", "2", "4", "8", "16", "32", "48", "64");
  LISTA("npdcch_Offset_RA", sib.npdcch_Offset_RA, "zero", "oneEighth", "oneFourth", "threeEighth");
  LISTA("npusch_ack_nack_numRepetitions_NB", sib.npusch_ack_nack_numRepetitions, "1", "2", "4", "8", "16", "32", "64", "128");
  LISTA("npusch_alpha", sib.npusch_alpha, "AL0", "AL04", "AL05", "AL06", "AL07", "AL08", "AL09", "AL1");
  LISTA("ue_TimersAndConstants_t300_NB", sib.t300, "2500", "4000", "6000", "10000", "15000", "25000", "40000", "60000");
  LISTA("ue_TimersAndConstants_t301_NB", sib.t301, "2500", "4000", "6000", "10000", "15000", "25000", "40000", "60000");
  LISTA("ue_TimersAndConstants_t310_NB", sib.t310, "0", "200", "500", "1000", "2000", "4000", "8000");
  LISTA("ue_TimersAndConstants_t311_NB", sib.t311, "1000", "3000", "5000", "10000", "15000", "20000", "30000");
  LISTA("ue_TimersAndConstants_n310_NB", sib.n310, "1", "2", "3", "4", "6", "8", "10", "20");
  LISTA("ue_TimersAndConstants_n311_NB", sib.n311, "1", "2", "3", "4", "5", "6", "8", "10");
  LISTA("poll_pdu", srb1.poll_pdu, "4", "8", "16", "32", "64", "128", "256", "10000");
  LISTA("poll_byte", srb1.poll_byte, "25", "50", "75", "100", "125", "250", "375", "500", "750", "1000", "1250", "1500", "2000",
        "3000", "10000");
  LISTA("max_retx_threshold", srb1.max_retx_threshold, "1", "2", "3", "4", "6", "8", "16", "32");
  // Los tres tiempos de SRB1: 5, 10 ... 250, 300 ... 500
  for (int ms = 0; ms <= 500; ms += ms < 250 ? 5 : 50) {
    const string v = std::to_string(ms);
    if (ms) IGUAL(ms <= 250 ? ms / 5 - 1 : 49 + (ms - 250) / 50, leer(pon(base, "timer_poll_retransmit", v)).c.srb1.t_poll_retransmit);
    IGUAL(ms <= 250 ? ms / 5 : 50 + (ms - 250) / 50, leer(pon(base, "timer_status_prohibit", v)).c.srb1.t_status_prohibit);
  }
  for (int ms = 0; ms <= 200; ms += ms < 100 ? 5 : 10)
    IGUAL(ms <= 100 ? ms / 5 : 20 + (ms - 100) / 10, leer(pon(base, "timer_reordering", std::to_string(ms))).c.srb1.t_reordering);
}

static void sin_secciones_opcionales() {
  string t = std::regex_replace(base, std::regex("srb1_parameters :[^}]*\\}"), "");
  t = std::regex_replace(t, std::regex("SCTP :[^}]*\\};"), "");
  t = std::regex_replace(t, std::regex("log_config :[^}]*\\};"), "");
  const Leido l = leer(t);
  VALE(l);
  IGUAL(54, l.c.srb1.t_poll_retransmit); IGUAL(5, l.c.srb1.max_retx_threshold); IGUAL(16, l.c.sctp_entrada);
  IGUAL(6, l.c.nivel[NB_REG_PHY]); IGUAL(0x15, l.c.detalle[NB_REG_MAC]);
}

static void errores() {
  const string cc = "eutra_band";
  RECHAZA(cambia(base, cc, "Nid_celll = 1;\n " + cc), "clave desconocida component_carriers.Nid_celll");
  RECHAZA(cambia(base, cc, "eutra_bnad"), "clave desconocida component_carriers.eutra_bnad");
  RECHAZA(cambia(base, "eNB_ID", "eNB_IDs"), "clave desconocida eNBs.eNB_IDs");
  RECHAZA(cambia(base, "Asn1_verbosity =", "Asn1_verbose ="), "clave desconocida Asn1_verbose");
  RECHAZA(std::regex_replace(base, std::regex("\n[ \t]*tx_gain[^\n]*"), ""), "falta component_carriers.tx_gain");
  RECHAZA(std::regex_replace(base, std::regex("\n[ \t]*downlink_frequency[^\n]*"), ""), "falta component_carriers.downlink_frequency");
  RECHAZA(pon(base, "downlink_frequency", "\"930\""), "component_carriers.downlink_frequency debe ser un entero");
  RECHAZA(std::regex_replace(base, std::regex("\n[ \t]*eNB_ID[^\n]*"), ""), "falta eNBs.eNB_ID");
  RECHAZA(pon(base, "eutra_band", "200"), "eutra_band = 200 fuera de rango");
  RECHAZA(pon(base, "Nid_cell", "504"), "Nid_cell = 504 fuera de rango");
  RECHAZA(pon(base, "N_RB_DL", "30"), "N_RB_DL = 30 no existe: use 6, 15, 25, 50, 75, 100");
  RECHAZA(pon(base, "nprach_Periodicity", "300"), "nprach_Periodicity = 300 no existe");
  RECHAZA(pon(base, "npdcch_StartSF_CSS_RA", "128"), "npdcch_StartSF_CSS_RA = 128 no existe");
  RECHAZA(pon(base, "npusch_alpha", "AL2"), "npusch_alpha = \"AL2\" no existe");
  RECHAZA(pon(base, "frame_type", "TDD"), "frame_type = \"TDD\" no existe: use FDD");
  RECHAZA(pon(base, "prefix_type", "EXTENDED"), "prefix_type = \"EXTENDED\" no existe");
  RECHAZA(pon(base, "node_function", "eNodeB_3GPP_BBU"), "node_function");
  RECHAZA(pon(base, "timer_poll_retransmit", "270"), "timer_poll_retransmit = 270 no existe");
  RECHAZA(pon(base, "timer_reordering", "105"), "timer_reordering = 105 no existe");
  RECHAZA(pon(base, "poll_pdu", "5"), "poll_pdu = 5 no existe");
  RECHAZA(pon(base, "mobile_network_code", "7"), "eNBs.mobile_network_code = \"7\" no vale");
  RECHAZA(pon(base, "mobile_country_code", "99a"), "mobile_country_code = \"99a\" no vale");
  RECHAZA(pon(base, "tracking_area_code", "70000"), "tracking_area_code = \"70000\" no vale");
  RECHAZA(cambia(base, "\"127.0.0.2\"", "\"@MME_IP@\""), "eNBs.mme_ip_address.ipv4 = \"@MME_IP@\" no es una dirección IPv4");
  RECHAZA(cambia(base, "\"127.0.0.2\"", "\"127.0.0.2/24\""), "va sin máscara");
  RECHAZA(pon(base, "ENB_IPV4_ADDRESS_FOR_S1_MME", "eth0"), "ENB_IPV4_ADDRESS_FOR_S1_MME = \"eth0\" no es");
  RECHAZA(pon(base, "eNB_name", "otro"), "no hay en eNBs ningún eNB_name = \"Narrowcast-NB-eNB\"");
  RECHAZA(cambia(base, "( \"Narrowcast-NB-eNB\")", "( \"a\", \"b\")"), "Active_eNBs debe nombrar un eNB y solo uno");
  RECHAZA(cambia(base, "srb1_parameters", "rrh_gw_config = ( { rrh_gw_active = \"yes\"; } );\n srb1_parameters"), "radios remotas");
  RECHAZA(cambia(base, "0xe00;", "0xe00 0xe01;"), "línea ");
  const string seis = pon(base, "N_RB_DL", "6");
  RECHAZA(seis + "NB_IoT_ajustes = { ul_receptor = \"heredado\"; };\n", "requiere ul_receptor = \"nuevo\"");
  RECHAZA(seis + "NB_IoT_ajustes = { modo_operacion = \"inband\"; };\n", "requiere modo_operacion = \"standalone\"");
  RECHAZA(base + "NB_IoT_ajustes = { ul_msg3_1807 = false; };\n", "ul_msg3_1807 = false ya no existe");
  RECHAZA(seis + "NB_IoT_ajustes = { tx_escala = 0; };\n", "requiere tx_escala de 1 o más");

  char error[600] = "";
  nb_config_t c;
  nb_ajustes_t a = fabrica;
  IGUAL(-1, nb_config_leer("/no/existe.conf", &c, &a, error, sizeof error));
  IGUAL(1, strstr(error, "no se puede leer") != nullptr);
}

static Leido con_ajustes(const string &dentro) { return leer(base + "NB_IoT_ajustes = { " + dentro + " };\n"); }

static void ajustes() {
  const Leido l = con_ajustes(
      "modo_operacion = \"inband\"; crs_lte = true; sib_rel13_5 = false; tx_escala = 0; tx_adelanto_4 = false; ul_receptor = \"ambos\";"
      "ul_msg3_1807 = true; ul_cfo_hz = -12.5; ul_en_nprach = true; ul_adaptativa = true; turno_sin_ack = true; ul_turbo2 = false; uss_g8 = false;"
      "cp_ciot = false; msg3_mcs = 7; inactividad = 20; paging = 4; depuracion = { volcado_ul = \"/tmp/x\"; volcado_ul_max = 5; };"
      "pruebas = { msg1_falso = 100; msg1b_falso = 0; hsfn_inicial = 1023; msg3_falso = true; };");
  VALE(l);
  const nb_ajustes_t &a = l.a;
  IGUAL(0, a.opmode); IGUAL(1, a.lte_crs); IGUAL(0, a.rel13_5); IGUAL(0, a.tx_shift); IGUAL(0, a.tx_lead4); IGUAL(2, a.ul_receptor);
  IGUAL(-125, a.ul_cfo * 10); IGUAL(1, a.ul_en_nprach); IGUAL(1, a.ul_adaptativa); IGUAL(1, a.turno_sin_ack); IGUAL(0, a.turbo2);
  IGUAL(0, a.uss_g8); IGUAL(0, a.cp_ciot); IGUAL(7, a.msg3_mcs); IGUAL(20, a.inactividad); IGUAL(4, a.paging); IGUAL(0, strcmp(a.ul_dump, "/tmp/x")); IGUAL(5, a.ul_dump_max);
  IGUAL(1, a.fake_msg1_def); IGUAL(100, a.fake_msg1); IGUAL(1, a.fake_msg1b_def); IGUAL(0, a.fake_msg1b); IGUAL(1023, a.hsfn_inicial);
  IGUAL(1, a.fake_msg3);
  free(const_cast<char *>(a.ul_dump));
  IGUAL(2, con_ajustes("modo_operacion = \"guardband\";").a.opmode);
  IGUAL(0, con_ajustes("ul_receptor = \"heredado\";").a.ul_receptor);
  IGUAL(30, con_ajustes("ul_cfo_hz = 3;").a.ul_cfo * 10);

  RECHAZA(base + "NB_IoT_ajustes = { tx_escla = 2; };", "clave desconocida NB_IoT_ajustes.tx_escla");
  RECHAZA(base + "NB_IoT_ajustes = { fix16 = true; };", "clave desconocida NB_IoT_ajustes.fix16");
  RECHAZA(base + "NB_IoT_ajustes = { tx_escala = 6; };", "fuera de rango");
  RECHAZA(base + "NB_IoT_ajustes = { uss_g8 = 1; };", "true o false");
  RECHAZA(base + "NB_IoT_ajustes = { msg3_mcs = \"2\"; };", "entero");
  RECHAZA(base + "NB_IoT_ajustes = { paging = true; };", "entero");
  RECHAZA(base + "NB_IoT_ajustes = { paging = 3; };", "paging = 3 no existe: use 0, 1, 2, 4, 8");
  RECHAZA(base + "NB_IoT_ajustes = { modo_operacion = \"solo\"; };", "inband, guardband, standalone");
  RECHAZA(base + "NB_IoT_ajustes = { ul_receptor = \"viejo\"; };", "heredado, nuevo, ambos");
  RECHAZA(base + "NB_IoT_ajustes = { pruebas = { msg4 = 1; }; };", "clave desconocida NB_IoT_ajustes.pruebas.msg4");
  RECHAZA(base + "NB_IoT_ajustes = 3;", "grupo");
}

int main(int argc, char **argv) {
  const char *ruta = argc > 1 ? argv[1] : "config/enb.fix21.conf.tmpl";
  std::ifstream f(ruta);
  if (!f) { printf("no se puede leer %s\n", ruta); return 2; }
  std::stringstream s;
  s << f.rdbuf();
  base = std::regex_replace(s.str(), std::regex("\r"), "");
  const char *const marcas[][2] = {{"@BAND@", "8"}, {"@UL_OFFSET@", "-45000000"}, {"@TX_GAIN@", "0"}, {"@MCC@", "999"},
                                   {"@MNC@", "70"}, {"@N_RB_DL@", "25"}, {"@MME_IP@", "127.0.0.2"}, {"@ENB_IP@", "127.0.0.1"}};
  for (const auto &m : marcas)
    base = std::regex_replace(base, std::regex(m[0]), m[1]);
  fabrica = nb_ajustes_vigentes;

  el_conf_de_campo();
  las_listas();
  sin_secciones_opcionales();
  errores();
  ajustes();
  if (fallos) { printf("config: %d de %d fallan\n", fallos, vistos); return 1; }
  printf("config: %d comprobaciones bien\n", vistos);
  return 0;
}
