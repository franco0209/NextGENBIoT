// Lector del .conf del eNB (nb_config.h). Sustituye al de OAI: mismas claves y mismo formato (libconfig), pero una clave
// desconocida, un tipo equivocado o un valor que no existe detienen el arranque en vez de dejar un valor cualquiera.
#include "nb_config.h"

#include <arpa/inet.h>
#include <libconfig.h>

#include <algorithm>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <initializer_list>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

nb_config_t nb_config_vigente;

namespace {

using std::string;
using std::string_view;

[[noreturn]] __attribute__((format(printf, 1, 2))) void mal(const char *formato, ...) {
  char frase[400];
  va_list a;
  va_start(a, formato);
  vsnprintf(frase, sizeof frase, formato, a);
  va_end(a);
  throw std::runtime_error(frase);
}

// Un grupo { ... } del .conf, con la ruta para nombrarlo en los errores
class Grupo {
 public:
  Grupo(config_setting_t *g, string ruta) : g_(g), ruta_(std::move(ruta)) {
    if (g_ && !config_setting_is_group(g_)) mal("%s debe ser un grupo { ... }", ruta_.c_str());
  }
  explicit operator bool() const { return g_ != nullptr; }
  config_setting_t *ver(const char *clave) const { return g_ ? config_setting_get_member(g_, clave) : nullptr; }
  string nombre(const char *clave) const { return ruta_.empty() ? clave : ruta_ + "." + clave; }
  Grupo grupo(const char *clave) const { return {ver(clave), nombre(clave)}; }

  // Para en la primera clave que no está en ninguna de las dos listas y cuenta las que no tienen efecto
  void admite(std::initializer_list<const char *> usadas, std::initializer_list<const char *> sin_efecto, int *contadas) const {
    const auto esta = [](std::initializer_list<const char *> l, const char *k) {
      return std::any_of(l.begin(), l.end(), [k](const char *x) { return !strcmp(x, k); });
    };
    for (int i = 0; g_ && i < config_setting_length(g_); i++) {
      const char *k = config_setting_name(config_setting_get_elem(g_, i));
      if (esta(usadas, k)) continue;
      if (!esta(sin_efecto, k)) mal("clave desconocida %s", nombre(k).c_str());
      if (contadas) ++*contadas;
    }
  }

  bool entero_si(const char *clave, long long &v) const {
    config_setting_t *m = ver(clave);
    if (!m) return false;
    const int t = config_setting_type(m);
    if (t != CONFIG_TYPE_INT && t != CONFIG_TYPE_INT64) mal("%s debe ser un entero", nombre(clave).c_str());
    v = t == CONFIG_TYPE_INT ? config_setting_get_int(m) : config_setting_get_int64(m);
    return true;
  }
  long long entero(const char *clave, long long por_defecto, long long minimo, long long maximo) const {
    long long v = por_defecto;
    entero_si(clave, v);
    if (v < minimo || v > maximo)
      mal("%s = %lld fuera de rango [%lld, %lld]", nombre(clave).c_str(), v, minimo, maximo);
    return v;
  }
  long long obligado(const char *clave, long long minimo, long long maximo) const {
    if (!ver(clave)) mal("falta %s", nombre(clave).c_str());
    return entero(clave, 0, minimo, maximo);
  }

  // Valor de una lista de números: devuelve su posición
  int lista(const char *clave, std::initializer_list<int> validos, int por_defecto) const {
    long long v = por_defecto;
    entero_si(clave, v);
    int i = 0;
    for (int x : validos) {
      if (x == v) return i;
      i++;
    }
    string l;
    for (int x : validos) l += (l.empty() ? "" : ", ") + std::to_string(x);
    mal("%s = %lld no existe: use %s", nombre(clave).c_str(), v, l.c_str());
  }

  const char *texto_si(const char *clave) const {
    config_setting_t *m = ver(clave);
    if (!m) return nullptr;
    if (config_setting_type(m) != CONFIG_TYPE_STRING) mal("%s debe ser un texto entre comillas", nombre(clave).c_str());
    return config_setting_get_string(m);
  }
  const char *texto_obligado(const char *clave) const {
    const char *t = texto_si(clave);
    if (!t) mal("falta %s", nombre(clave).c_str());
    return t;
  }
  // Valor de una lista de nombres: devuelve su posición
  int nombres(const char *clave, std::initializer_list<const char *> validos, int por_defecto) const {
    const char *t = texto_si(clave);
    if (!t) return por_defecto;
    int i = 0;
    for (const char *x : validos) {
      if (!strcmp(x, t)) return i;
      i++;
    }
    string l;
    for (const char *x : validos) l += (l.empty() ? "" : ", ") + string(x);
    mal("%s = \"%s\" no existe: use %s", nombre(clave).c_str(), t, l.c_str());
  }

  void logico(const char *clave, int &destino) const {
    config_setting_t *m = ver(clave);
    if (!m) return;
    if (config_setting_type(m) != CONFIG_TYPE_BOOL) mal("%s debe ser true o false", nombre(clave).c_str());
    destino = config_setting_get_bool(m);
  }

 private:
  config_setting_t *g_;
  string ruta_;
};

template <size_t N>
void copia(char (&destino)[N], const char *texto, const string &clave) {
  if (strlen(texto) >= N) mal("%s es demasiado largo (máximo %zu caracteres)", clave.c_str(), N - 1);
  strcpy(destino, texto);
}

uint16_t cifras(const Grupo &g, const char *clave, size_t minimo, size_t maximo, long tope) {
  const string_view t = g.texto_obligado(clave);
  const bool ok = t.size() >= minimo && t.size() <= maximo && std::all_of(t.begin(), t.end(), [](char c) { return c >= '0' && c <= '9'; });
  if (!ok || atol(t.data()) > tope) mal("%s = \"%s\" no vale: son de %zu a %zu cifras", g.nombre(clave).c_str(), t.data(), minimo, maximo);
  return (uint16_t)atol(t.data());
}

// "192.168.1.2" o "192.168.1.2/24"
uint32_t ipv4(const char *texto, const string &clave) {
  char sola[64];
  snprintf(sola, sizeof sola, "%.*s", (int)strcspn(texto, "/"), texto);
  in_addr a;
  if (inet_pton(AF_INET, sola, &a) != 1) mal("%s = \"%s\" no es una dirección IPv4", clave.c_str(), texto);
  return a.s_addr;
}

// --------------------------------------------------------------- NB_IoT_ajustes (common/utils/nb_ajustes.h)
void ajustes(const Grupo &g, nb_ajustes_t &a) {
  if (!g) return;
  g.admite({"modo_operacion", "crs_lte", "sib_rel13_5", "tx_escala", "tx_adelanto_4", "ul_receptor", "ul_msg3_1807", "ul_cfo_hz",
            "ul_en_nprach", "ul_adaptativa", "turno_sin_ack", "ul_turbo2", "uss_g8", "cp_ciot", "msg3_mcs", "inactividad", "paging", "depuracion", "pruebas"},
           {}, nullptr);
  static const int modos[] = {0, 2, 3};   // los de MasterInformationBlock-NB que usa el PHY
  a.opmode = modos[g.nombres("modo_operacion", {"inband", "guardband", "standalone"}, a.opmode == 0 ? 0 : a.opmode == 2 ? 1 : 2)];
  g.logico("crs_lte", a.lte_crs);
  g.logico("sib_rel13_5", a.rel13_5);
  a.tx_shift = (int)g.entero("tx_escala", a.tx_shift, 0, 5);
  g.logico("tx_adelanto_4", a.tx_lead4);
  a.ul_receptor = g.nombres("ul_receptor", {"heredado", "nuevo", "ambos"}, a.ul_receptor);
  int centrada = 1;
  g.logico("ul_msg3_1807", centrada);
  if (!centrada) mal("ul_msg3_1807 = false ya no existe: era la demodulación de LTE de OAI");
  if (config_setting_t *m = g.ver("ul_cfo_hz")) {
    const int t = config_setting_type(m);
    if (t == CONFIG_TYPE_FLOAT) a.ul_cfo = config_setting_get_float(m);
    else if (t == CONFIG_TYPE_INT) a.ul_cfo = config_setting_get_int(m);
    else mal("%s debe ser un número", g.nombre("ul_cfo_hz").c_str());
  }
  g.logico("ul_en_nprach", a.ul_en_nprach);
  g.logico("ul_adaptativa", a.ul_adaptativa);
  g.logico("turno_sin_ack", a.turno_sin_ack);
  g.logico("ul_turbo2", a.turbo2);
  g.logico("uss_g8", a.uss_g8);
  g.logico("cp_ciot", a.cp_ciot);
  a.msg3_mcs = (int)g.entero("msg3_mcs", a.msg3_mcs, 0, 7);
  a.inactividad = (int)g.entero("inactividad", a.inactividad, 0, 86400);
  static const int repite[] = {0, 1, 2, 4, 8};
  a.paging = repite[g.lista("paging", {0, 1, 2, 4, 8}, a.paging)];

  const Grupo dep = g.grupo("depuracion");
  dep.admite({"volcado_ul", "volcado_ul_max"}, {}, nullptr);
  if (const char *t = dep.texto_si("volcado_ul")) a.ul_dump = strdup(t);
  a.ul_dump_max = (int)dep.entero("volcado_ul_max", a.ul_dump_max, 1, 10000000);

  const Grupo pru = g.grupo("pruebas");
  pru.admite({"msg1_falso", "msg1b_falso", "hsfn_inicial", "msg3_falso"}, {}, nullptr);
  const auto msg1 = [&pru](const char *clave, int &hay, int &cuando) {
    if (!pru.ver(clave)) return;
    cuando = (int)pru.entero(clave, 0, 0, 1024 * 10240 - 1);
    hay = 1;
  };
  msg1("msg1_falso", a.fake_msg1_def, a.fake_msg1);
  msg1("msg1b_falso", a.fake_msg1b_def, a.fake_msg1b);
  a.hsfn_inicial = (int)pru.entero("hsfn_inicial", a.hsfn_inicial, 0, 1023);
  pru.logico("msg3_falso", a.fake_msg3);
}

// --------------------------------------------------------------- la portadora: radio y SIB
void portadora(const Grupo &g, nb_config_t &c) {
  g.admite(
      {"node_function", "node_timing", "node_synch_ref", "frame_type", "prefix_type", "eutra_band", "downlink_frequency",
       "uplink_frequency_offset", "Nid_cell", "N_RB_DL", "nb_antenna_ports", "nb_antennas_tx", "nb_antennas_rx", "tx_gain", "rx_gain",
       "pcch_default_PagingCycle", "rach_raResponseWindowSize_NB", "rach_macContentionResolutionTimer_NB", "rach_powerRampingStep_NB",
       "rach_preambleInitialReceivedTargetPower_NB", "rach_preambleTransMax_CE_NB", "bcch_modificationPeriodCoeff_NB",
       "pcch_defaultPagingCycle_NB", "nprach_CP_Length", "npdsch_nrs_Power", "npusch_ack_nack_numRepetitions_NB",
       "npusch_threeTone_CyclicShift_r13", "npusch_sixTone_CyclicShift_r13", "npusch_groupHoppingEnabled",
       "npusch_groupAssignmentNPUSCH_r13",
       "npusch_p0_NominalNPUSCH", "npusch_alpha", "deltaPreambleMsg3", "ue_TimersAndConstants_t300_NB", "ue_TimersAndConstants_t301_NB",
       "ue_TimersAndConstants_t310_NB", "ue_TimersAndConstants_t311_NB", "ue_TimersAndConstants_n310_NB", "ue_TimersAndConstants_n311_NB",
       "nprach_Periodicity", "nprach_StartTime", "nprach_SubcarrierOffset", "nprach_NumSubcarriers", "nprach_SubcarrierMSG3_RangeStart",
       "maxNumPreambleAttemptCE_NB", "npdcch_NumRepetitions_RA", "npdcch_StartSF_CSS_RA", "npdcch_Offset_RA"},
      // Sin efecto: las de LTE; las de NB-IoT que el SIB2 nunca llevó; y numRepetitionsPerPreambleAttempt, porque al aire
      // salió siempre n1 (docs/correcciones.md, O10)
      {"nprach_rsrp_range", "npusch_srs_SubframeConfig_NB", "dl_GapThreshold_NB", "dl_GapPeriodicity_NB", "dl_GapDurationCoeff_NB",
       "tdd_config", "tdd_config_s", "Nid_cell_mbsfn", "prach_root", "prach_config_index", "prach_high_speed", "prach_zero_correlation",
       "prach_freq_offset", "pucch_delta_shift", "pucch_nRB_CQI", "pucch_nCS_AN", "pucch_n1_AN", "pdsch_referenceSignalPower", "pdsch_p_b",
       "pusch_n_SB", "pusch_hoppingMode", "pusch_hoppingOffset", "pusch_enable64QAM", "pusch_groupHoppingEnabled", "pusch_groupAssignment",
       "pusch_sequenceHoppingEnabled", "pusch_nDMRS1", "phich_duration", "phich_resource", "srs_enable", "srs_BandwidthConfig",
       "srs_SubframeConfig", "srs_ackNackST", "srs_MaxUpPts", "pusch_p0_Nominal", "pusch_alpha", "pucch_p0_Nominal", "msg3_delta_Preamble",
       "pucch_deltaF_Format1", "pucch_deltaF_Format1b", "pucch_deltaF_Format2", "pucch_deltaF_Format2a", "pucch_deltaF_Format2b",
       "rach_numberOfRA_Preambles", "rach_preamblesGroupAConfig", "rach_sizeOfRA_PreamblesGroupA", "rach_messageSizeGroupA",
       "rach_messagePowerOffsetGroupB", "rach_powerRampingStep", "rach_preambleInitialReceivedTargetPower", "rach_preambleTransMax",
       "rach_raResponseWindowSize", "rach_macContentionResolutionTimer", "rach_maxHARQ_Msg3Tx", "pcch_nB", "bcch_modificationPeriodCoeff",
       "ue_TimersAndConstants_t300", "ue_TimersAndConstants_t301", "ue_TimersAndConstants_t310", "ue_TimersAndConstants_t311",
       "ue_TimersAndConstants_n310", "ue_TimersAndConstants_n311", "ue_TransmissionMode", "ue_TransmissionMode_NB",
       "numRepetitionsPerPreambleAttempt"},
      &c.claves_sin_efecto);

  g.nombres("node_function", {"eNodeB_3GPP"}, 0);
  c.reloj_de_otro = g.nombres("node_timing", {"synch_to_ext_device", "synch_to_other"}, 0);
  c.node_synch_ref = (int)g.entero("node_synch_ref", 0, -1, 0);
  g.nombres("frame_type", {"FDD"}, 0);
  g.nombres("prefix_type", {"NORMAL"}, 0);

  c.eutra_band = (int)g.obligado("eutra_band", 1, 85);
  c.downlink_frequency = (uint32_t)g.obligado("downlink_frequency", 400000000LL, 4294967295LL);
  c.uplink_frequency_offset = (int32_t)g.obligado("uplink_frequency_offset", -1000000000LL, 1000000000LL);
  c.Nid_cell = (int)g.obligado("Nid_cell", 0, 503);
  c.N_RB_DL = (int)g.obligado("N_RB_DL", 6, 100);
  g.lista("N_RB_DL", {6, 15, 25, 50, 75, 100}, 25);
  c.tx_gain = (int)g.obligado("tx_gain", -200, 200);
  c.rx_gain = (int)g.obligado("rx_gain", -200, 200);
  c.nb_antenna_ports = (int)g.entero("nb_antenna_ports", 1, 1, 2);
  c.nb_antennas_tx = (int)g.entero("nb_antennas_tx", 1, 1, 2);
  c.nb_antennas_rx = (int)g.entero("nb_antennas_rx", 1, 1, 2);
  c.drx_s1 = g.lista("pcch_default_PagingCycle", {32, 64, 128, 256}, 128);

  // SIB2: lo que falte toma el valor probado en campo (config/enb.fix21.conf.tmpl)
  auto &s = c.sib;
  s.rach_raResponseWindowSize = g.lista("rach_raResponseWindowSize_NB", {2, 3, 4, 5, 6, 7, 8, 10}, 2);
  s.rach_macContentionResolutionTimer = g.lista("rach_macContentionResolutionTimer_NB", {1, 2, 3, 4, 8, 16, 32, 64}, 4);
  s.rach_powerRampingStep = g.lista("rach_powerRampingStep_NB", {0, 2, 4, 6}, 2);
  s.rach_preambleInitialReceivedTargetPower = g.lista("rach_preambleInitialReceivedTargetPower_NB",
      {-120, -118, -116, -114, -112, -110, -108, -106, -104, -102, -100, -98, -96, -94, -92, -90}, -100);
  s.rach_preambleTransMax_CE = g.lista("rach_preambleTransMax_CE_NB", {3, 4, 5, 6, 7, 8, 10, 20, 50, 100, 200}, 10);
  s.bcch_modificationPeriodCoeff = g.lista("bcch_modificationPeriodCoeff_NB", {16, 32, 64, 128}, 16);
  s.pcch_defaultPagingCycle = g.lista("pcch_defaultPagingCycle_NB", {128, 256, 512, 1024}, 256);
  s.nprach_CP_Length = g.lista("nprach_CP_Length", {0, 1}, 0);
  s.nprach_Periodicity = g.lista("nprach_Periodicity", {40, 80, 160, 240, 320, 640, 1280, 2560}, 320);
  s.nprach_StartTime = g.lista("nprach_StartTime", {8, 16, 32, 64, 128, 256, 512, 1024}, 8);
  s.nprach_SubcarrierOffset = g.lista("nprach_SubcarrierOffset", {0, 12, 24, 36, 2, 18, 34}, 0);
  s.nprach_NumSubcarriers = g.lista("nprach_NumSubcarriers", {12, 24, 36, 48}, 12);
  s.nprach_SubcarrierMSG3_RangeStart = g.nombres("nprach_SubcarrierMSG3_RangeStart", {"zero", "oneThird", "twoThird", "one"}, 3);
  s.maxNumPreambleAttemptCE = g.lista("maxNumPreambleAttemptCE_NB", {3, 4, 5, 6, 7, 8, 10}, 10);
  s.npdcch_NumRepetitions_RA = g.lista("npdcch_NumRepetitions_RA", {1, 2, 4, 8, 16, 32, 64, 128, 256, 512, 1024, 2048}, 16);
  // El primer valor es 1,5: en el .conf se escribe 1, como siempre
  s.npdcch_StartSF_CSS_RA = g.lista("npdcch_StartSF_CSS_RA", {1, 2, 4, 8, 16, 32, 48, 64}, 16);
  s.npdcch_Offset_RA = g.nombres("npdcch_Offset_RA", {"zero", "oneEighth", "oneFourth", "threeEighth"}, 0);
  s.npdsch_nrs_Power = (int)g.entero("npdsch_nrs_Power", 0, -60, 50);
  s.npusch_ack_nack_numRepetitions = g.lista("npusch_ack_nack_numRepetitions_NB", {1, 2, 4, 8, 16, 32, 64, 128}, 1);
  s.npusch_threeTone_CyclicShift = (int)g.entero("npusch_threeTone_CyclicShift_r13", 0, 0, 2);
  s.npusch_sixTone_CyclicShift = (int)g.entero("npusch_sixTone_CyclicShift_r13", 0, 0, 3);
  s.npusch_groupHoppingEnabled = g.nombres("npusch_groupHoppingEnabled", {"DISABLE", "ENABLE"}, 0);
  s.npusch_groupAssignment = (int)g.entero("npusch_groupAssignmentNPUSCH_r13", 0, 0, 29);
  s.npusch_p0_Nominal = (int)g.entero("npusch_p0_NominalNPUSCH", -82, -126, 24);
  s.npusch_alpha = g.nombres("npusch_alpha", {"AL0", "AL04", "AL05", "AL06", "AL07", "AL08", "AL09", "AL1"}, 7);
  s.deltaPreambleMsg3 = (int)g.entero("deltaPreambleMsg3", 6, -1, 6);
  const std::initializer_list<int> t30x = {2500, 4000, 6000, 10000, 15000, 25000, 40000, 60000};
  s.t300 = g.lista("ue_TimersAndConstants_t300_NB", t30x, 25000);
  s.t301 = g.lista("ue_TimersAndConstants_t301_NB", t30x, 2500);
  s.t310 = g.lista("ue_TimersAndConstants_t310_NB", {0, 200, 500, 1000, 2000, 4000, 8000}, 1000);
  s.t311 = g.lista("ue_TimersAndConstants_t311_NB", {1000, 3000, 5000, 10000, 15000, 20000, 30000}, 10000);
  s.n310 = g.lista("ue_TimersAndConstants_n310_NB", {1, 2, 3, 4, 6, 8, 10, 20}, 20);
  s.n311 = g.lista("ue_TimersAndConstants_n311_NB", {1, 2, 3, 4, 5, 6, 8, 10}, 1);
}

// --------------------------------------------------------------- SRB1
void srb1(const Grupo &g, nb_config_t &c) {
  g.admite({"timer_poll_retransmit", "timer_reordering", "timer_status_prohibit", "poll_pdu", "poll_byte", "max_retx_threshold"}, {}, nullptr);
  // ms 0..250 de 5 en 5 y después de 50 en 50 hasta 500; el sondeo empieza en 5
  const auto tiempo = [&g](const char *clave, int primero, int por_defecto) {
    const long long v = g.entero(clave, por_defecto, primero, 500);
    if (v <= 250 ? v % 5 : v % 50) mal("%s = %lld no existe: de 5 en 5 hasta 250 y de 50 en 50 hasta 500", g.nombre(clave).c_str(), v);
    return (int)(v <= 250 ? (v - primero) / 5 : (250 - primero) / 5 + (v - 250) / 50);
  };
  c.srb1.t_poll_retransmit = tiempo("timer_poll_retransmit", 5, 500);
  c.srb1.t_status_prohibit = tiempo("timer_status_prohibit", 0, 0);
  const long long r = g.entero("timer_reordering", 35, 0, 200);
  if (r <= 100 ? r % 5 : r % 10) mal("%s = %lld no existe: de 5 en 5 hasta 100 y de 10 en 10 hasta 200", g.nombre("timer_reordering").c_str(), r);
  c.srb1.t_reordering = (int)(r <= 100 ? r / 5 : 20 + (r - 100) / 10);
  // 10000 o más: sin límite
  const auto tope = [&g](const char *clave, std::initializer_list<int> validos, int por_defecto) {
    long long v = por_defecto;
    g.entero_si(clave, v);
    return v >= 10000 ? (int)validos.size() : g.lista(clave, validos, por_defecto);
  };
  c.srb1.poll_pdu = tope("poll_pdu", {4, 8, 16, 32, 64, 128, 256}, 4);
  c.srb1.poll_byte = tope("poll_byte", {25, 50, 75, 100, 125, 250, 375, 500, 750, 1000, 1250, 1500, 2000, 3000}, 99999);
  c.srb1.max_retx_threshold = g.lista("max_retx_threshold", {1, 2, 3, 4, 6, 8, 16, 32}, 8);
}

// --------------------------------------------------------------- MME, direcciones y registro
void red(const Grupo &e, nb_config_t &c) {
  config_setting_t *l = e.ver("mme_ip_address");
  if (!l || !config_setting_is_list(l) || config_setting_length(l) < 1) mal("falta %s = ( { ipv4 = \"...\"; } )", e.nombre("mme_ip_address").c_str());
  c.mmes = config_setting_length(l);
  if (c.mmes > 10) mal("%s: caben 10 MME como mucho", e.nombre("mme_ip_address").c_str());   // S1AP usa el primero
  for (int i = 0; i < c.mmes; i++) {
    const Grupo m(config_setting_get_elem(l, i), e.nombre("mme_ip_address"));
    m.admite({"ipv4", "ipv6", "active", "preference"}, {}, nullptr);
    const char *p = m.texto_si("preference");
    const int cual = m.nombres("preference", {"ipv4", "ipv6", "no"}, 0);
    const char *v4 = m.texto_si("ipv4"), *v6 = m.texto_si("ipv6");
    const bool usa4 = cual != 1, usa6 = cual == 1 || (p && cual == 2);
    if (usa4 && !v4) mal("falta %s", m.nombre("ipv4").c_str());
    if (cual == 1 && !v6) mal("falta %s", m.nombre("ipv6").c_str());
    if (usa4 && strchr(v4, '/')) mal("%s = \"%s\": la dirección del MME va sin máscara", m.nombre("ipv4").c_str(), v4);
    if (usa4) ipv4(v4, m.nombre("ipv4"));
    if (i) continue;
    if (v4) copia(c.mme_ipv4, v4, m.nombre("ipv4"));
    if (v6) copia(c.mme_ipv6, v6, m.nombre("ipv6"));
    c.mme_usa_ipv4 = usa4;
    c.mme_usa_ipv6 = usa6;
  }

  const Grupo s = e.grupo("SCTP");
  s.admite({"SCTP_INSTREAMS", "SCTP_OUTSTREAMS"}, {}, nullptr);
  c.sctp_entrada = (uint16_t)s.entero("SCTP_INSTREAMS", 16, 1, 65535);
  c.sctp_salida = (uint16_t)s.entero("SCTP_OUTSTREAMS", 16, 1, 65535);

  const Grupo n = e.grupo("NETWORK_INTERFACES");
  if (!n) mal("falta %s", e.nombre("NETWORK_INTERFACES").c_str());
  n.admite({"ENB_IPV4_ADDRESS_FOR_S1_MME", "ENB_IPV4_ADDRESS_FOR_S1U", "ENB_PORT_FOR_S1U"},
           {"ENB_INTERFACE_NAME_FOR_S1_MME", "ENB_INTERFACE_NAME_FOR_S1U"}, &c.claves_sin_efecto);
  const char *mme = n.texto_obligado("ENB_IPV4_ADDRESS_FOR_S1_MME"), *u = n.texto_si("ENB_IPV4_ADDRESS_FOR_S1U");
  c.ip_s1_mme = ipv4(mme, n.nombre("ENB_IPV4_ADDRESS_FOR_S1_MME"));
  c.ip_s1u = u ? ipv4(u, n.nombre("ENB_IPV4_ADDRESS_FOR_S1U")) : c.ip_s1_mme;
  c.puerto_s1u = (uint16_t)n.entero("ENB_PORT_FOR_S1U", 2152, 1, 65535);
}

void registro(const Grupo &g, nb_config_t &c) {
  static const char *const nivel[NB_REGISTROS] = {"global_log_level", "hw_log_level", "phy_log_level", "mac_log_level", "rlc_log_level",
                                                  "pdcp_log_level", "rrc_log_level", "gtpu_log_level", "udp_log_level", "osa_log_level"};
  static const char *const detalle[NB_REGISTROS] = {"global_log_verbosity", "hw_log_verbosity", "phy_log_verbosity", "mac_log_verbosity",
                                                    "rlc_log_verbosity", "pdcp_log_verbosity", "rrc_log_verbosity", "gtpu_log_verbosity",
                                                    "udp_log_verbosity", "osa_log_verbosity"};
  g.admite({"global_log_level", "hw_log_level", "phy_log_level", "mac_log_level", "rlc_log_level", "pdcp_log_level", "rrc_log_level",
            "gtpu_log_level", "udp_log_level", "osa_log_level", "global_log_verbosity", "hw_log_verbosity", "phy_log_verbosity",
            "mac_log_verbosity", "rlc_log_verbosity", "pdcp_log_verbosity", "rrc_log_verbosity", "gtpu_log_verbosity", "udp_log_verbosity",
            "osa_log_verbosity"}, {}, nullptr);
  static const int bits[] = {0x0, 0x5, 0x15, 0x35, 0x75};
  for (int i = 0; i < NB_REGISTROS; i++) {
    c.nivel[i] = g.nombres(nivel[i], {"emerg", "alert", "crit", "error", "warn", "notice", "info", "debug", "file", "trace"}, 6);
    c.detalle[i] = bits[g.nombres(detalle[i], {"none", "low", "medium", "high", "full"}, 2)];
  }
}

// --------------------------------------------------------------- el archivo
void leer(const Grupo &raiz, nb_config_t &c, nb_ajustes_t &a) {
  raiz.admite({"Active_eNBs", "eNBs", "NB_IoT_ajustes"}, {"Asn1_verbosity"}, &c.claves_sin_efecto);
  ajustes(raiz.grupo("NB_IoT_ajustes"), a);

  config_setting_t *activos = raiz.ver("Active_eNBs"), *todos = raiz.ver("eNBs");
  if (!activos || config_setting_length(activos) != 1) mal("Active_eNBs debe nombrar un eNB y solo uno");
  const char *activo = config_setting_get_string_elem(activos, 0);
  if (!activo) mal("Active_eNBs debe nombrar el eNB entre comillas");
  if (!todos || !config_setting_is_list(todos)) mal("falta la lista eNBs = ( { ... } )");

  config_setting_t *elegido = nullptr;
  for (int i = 0; i < config_setting_length(todos) && !elegido; i++) {
    const Grupo e(config_setting_get_elem(todos, i), "eNBs");
    if (!strcmp(e.texto_obligado("eNB_name"), activo)) elegido = config_setting_get_elem(todos, i);
  }
  if (!elegido) mal("no hay en eNBs ningún eNB_name = \"%s\"", activo);

  const Grupo e(elegido, "eNBs");
  e.admite({"eNB_ID", "cell_type", "eNB_name", "tracking_area_code", "mobile_country_code", "mobile_network_code", "component_carriers",
            "srb1_parameters", "SCTP", "mme_ip_address", "NETWORK_INTERFACES", "log_config"},
           {"NETWORK_CONTROLLER", "otg_config", "rrh_gw_config"}, &c.claves_sin_efecto);
  c.eNB_ID = (uint32_t)e.obligado("eNB_ID", 0, 0xfffff);
  c.celda_domestica = e.nombres("cell_type", {"CELL_MACRO_ENB", "CELL_HOME_ENB"}, 0);
  copia(c.eNB_name, activo, e.nombre("eNB_name"));
  c.tac = cifras(e, "tracking_area_code", 1, 5, 65535);
  c.mcc = cifras(e, "mobile_country_code", 3, 3, 999);
  c.mnc = cifras(e, "mobile_network_code", 2, 3, 999);
  c.mnc_cifras = (uint8_t)strlen(e.texto_si("mobile_network_code"));

  // Una radio remota dejó de existir: que no parezca que se usa
  if (config_setting_t *r = e.ver("rrh_gw_config"))
    for (int i = 0; i < config_setting_length(r); i++)
      if (const char *x = Grupo(config_setting_get_elem(r, i), "rrh_gw_config").texto_si("rrh_gw_active"))
        if (!strcmp(x, "yes")) mal("rrh_gw_config: este eNB no lleva radios remotas");

  config_setting_t *cc = e.ver("component_carriers");
  if (!cc || !config_setting_is_list(cc) || config_setting_length(cc) != 1)
    mal("%s debe tener una portadora y solo una", e.nombre("component_carriers").c_str());
  portadora(Grupo(config_setting_get_elem(cc, 0), "component_carriers"), c);
  srb1(e.grupo("srb1_parameters"), c);
  red(e, c);
  registro(e.grupo("log_config"), c);

  if (c.N_RB_DL == 6) {
    if (a.opmode != 3) mal("1,92 MS/s (N_RB_DL = 6) requiere modo_operacion = \"standalone\"");
    if (a.ul_receptor != 1) mal("1,92 MS/s (N_RB_DL = 6) requiere ul_receptor = \"nuevo\"");
    if (a.tx_shift < 1) mal("1,92 MS/s (N_RB_DL = 6) requiere tx_escala de 1 o más");
  }
}

int con(config_t &cfg, int leido, const char *origen, nb_config_t *c, nb_ajustes_t *aj, char *error, size_t cabe) {
  int estado = -1;
  try {
    if (!leido) mal("línea %d: %s", config_error_line(&cfg), config_error_text(&cfg));
    nb_config_t nueva = {};
    nb_ajustes_t a = *aj;
    leer(Grupo(config_root_setting(&cfg), ""), nueva, a);
    *c = nueva;
    *aj = a;
    estado = 0;
  } catch (const std::exception &x) {
    snprintf(error, cabe, "%s: %s", origen, x.what());
  }
  config_destroy(&cfg);
  return estado;
}

}  // namespace

extern "C" int nb_config_leer(const char *archivo, nb_config_t *c, nb_ajustes_t *aj, char *error, size_t cabe) {
  config_t cfg;
  config_init(&cfg);
  const int leido = config_read_file(&cfg, archivo);
  if (!leido && !config_error_line(&cfg)) {
    snprintf(error, cabe, "%s: no se puede leer", archivo);
    config_destroy(&cfg);
    return -1;
  }
  return con(cfg, leido, archivo, c, aj, error, cabe);
}

extern "C" int nb_config_leer_texto(const char *texto, nb_config_t *c, nb_ajustes_t *aj, char *error, size_t cabe) {
  config_t cfg;
  config_init(&cfg);
  return con(cfg, config_read_string(&cfg, texto), "texto", c, aj, error, cabe);
}
