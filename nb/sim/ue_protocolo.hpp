// nextGeNBIot: UE NB-IoT simulado que cierra el lazo con el eNB sin radio (docs/ue-simulado.md). Envía el preámbulo
// NPRACH, sigue la bajada (ue_bajada.hpp), transmite NPUSCH (ue_npusch.hpp) y recorre el acceso hasta NAS: RAR, Msg3,
// Msg4 y contención, ACK, Msg5 con una petición NAS, estado RLC, NAS de bajada y su respuesta.
//
// Es un UE «de libro»: los tiempos, los tamaños de bloque y los formatos salen de TS 36.211/212/213/321/322/331, no del
// código del eNB. Si el eNB se aparta de la norma, el lazo no se cierra y el registro dice dónde.
//
// Sin canal, toda pérdida es un ERROR. Con canal (opciones_ue::canal) el módem hace lo que uno real cuando algo no llega:
// repite el preámbulo, contesta NACK, suma reenvíos y repite en RLC. Lo que se lleva el canal se anota como PERDIDA; ERROR
// sigue siendo solo lo que el eNB hace fuera de norma. Cada acceso acaba en una línea RESUMEN.
//
// Con NAS de verdad (opciones_ue::imsi, ue_nas.hpp) el módem se registra en un núcleo real y, al soltarlo la red, se duerme: solo
// abre los ojos en su subtrama de avisos (TS 36.304 7, con la configuración leída del SIB2) y vuelve a entrar si le llaman.
#pragma once
#include <algorithm>
#include <cstdarg>
#include <cstdio>
#include <deque>
#include <memory>
#include <string>
#include <vector>
#include "canal.hpp"
#include "ue_bajada.hpp"
#include "ue_nas.hpp"
#include "ue_npusch.hpp"
#include "ue_receptor.hpp"
#include "ue_rlc.hpp"

namespace nb::sim {

// TS 36.213: tablas 16.4.1.5.1-1 (NPDSCH) y 16.5.1.2-2 (NPUSCH); 0 = no permitido
inline constexpr int TBS_BAJADA[13][8] = {
    {16, 32, 56, 88, 120, 152, 208, 256},     {24, 56, 88, 144, 176, 208, 256, 344},
    {32, 72, 144, 176, 208, 256, 328, 424},   {40, 104, 176, 208, 256, 328, 440, 568},
    {56, 120, 208, 256, 328, 408, 552, 680},  {72, 144, 224, 328, 424, 504, 680, 0},
    {88, 176, 256, 392, 504, 600, 0, 0},      {104, 224, 328, 472, 584, 680, 0, 0},
    {120, 256, 392, 536, 680, 0, 0, 0},       {136, 296, 456, 616, 0, 0, 0, 0},
    {144, 328, 504, 680, 0, 0, 0, 0},         {176, 376, 584, 0, 0, 0, 0, 0},
    {208, 440, 680, 0, 0, 0, 0, 0}};
inline constexpr int TBS_SUBIDA[13][8] = {
    {16, 32, 56, 88, 120, 152, 208, 256},     {24, 56, 88, 144, 176, 208, 256, 344},
    {32, 72, 144, 176, 208, 256, 328, 424},   {40, 104, 176, 208, 256, 328, 440, 568},
    {56, 120, 208, 256, 328, 408, 552, 680},  {72, 144, 224, 328, 424, 504, 680, 872},
    {88, 176, 256, 392, 504, 600, 808, 1000}, {104, 224, 328, 472, 584, 712, 1000, 0},
    {120, 256, 392, 536, 680, 808, 0, 0},     {136, 296, 456, 616, 776, 936, 0, 0},
    {144, 328, 504, 680, 872, 1000, 0, 0},    {176, 376, 584, 776, 1000, 0, 0, 0},
    {208, 440, 680, 1000, 0, 0, 0, 0}};

inline constexpr int N_SF_BAJADA[8] = {1, 2, 3, 4, 5, 6, 8, 10};
inline constexpr int N_REP_BAJADA[16] = {1, 2, 4, 8, 16, 32, 64, 128, 192, 256, 384, 512, 768, 1024, 1536, 2048};
inline constexpr uint16_t P_RNTI = 0xFFFE;

struct opciones_ue {
  int pci = 0, n_rb = 25, prb = 22;
  int preambulo = 3;                 // subportadora NPRACH inicial (0..11): es el RAPID
  long desde = 2000;                 // primera subtrama absoluta en que puede enviar el preámbulo
  int nprach_periodo = 320, nprach_inicio = 8;
  int sib1_info = 10, si_tbs = 680, si_nsf = 8;
  int rmax_css = 16, g_css = 16, rmax_uss = 4, g_uss = 8;   // espacios de búsqueda (USS: desplazamiento 1/4)
  double amplitud = 300;             // de la señal transmitida, en LSB
  int retardo = 0;                   // de ida y vuelta, en muestras a 7,68 MS/s
  std::string fallo;                 // "", "mudo", "desfase" (controles negativos), "nack" (Msg4), "nackdl" (datos),
                                     // "sordodl" (un bloque de datos que no se oye) o "rlcmalo" (PDU de RLC mal formadas),
                                     // "rrcmalo" (mensajes RRC que no tocan, tras el Msg5) o "rrcantes" (antes del Msg5)
  int rlc_malo = 0;                  // con "rlcmalo": solo esta (1..6); 0: las seis
  uint32_t semilla = 0;              // 0: el Msg3 lleva la identidad original
  int pierde = 0;                    // una de cada tantas subidas de datos no sale al aire: el eNB tiene que pedirla otra vez
  int largo_nas = 0;                 // bytes del NAS del Msg5; 0: la petición corta
  bool espera_release = false;       // el MME liberará el contexto: se espera el RRCConnectionRelease-NB
  int veces = 1;                     // accesos completos seguidos, como un módem que se reinicia
  int reposo = 0;                    // acceso estando conectado: 1, con datos nuevos cuando ya no hay turnos; 2, en plena bajada
  int causa = -1;                    // establishmentCause-r13 del Msg3 (0..7); -1: mo-Signalling
  int stmsi = 0;                     // identidad del Msg3: 0, aleatoria; 1, S-TMSI en los accesos pares; 2, en los impares
  bool esm = false;                  // el Attach pide el procedimiento de información ESM
  int gummei = 0;                    // registeredMME en el Msg5: 1, con PLMN; 2, sin él
  bool desaparece = false;           // se queda sin batería al recibir el NAS de bajada: ni oye ni transmite
  canal_ue canal;                    // ruido, desvanecimiento y desfase de frecuencia; apagado, el módem de libro
  std::string imsi;                  // con NAS de verdad, para un núcleo real (siempre con canal); "": los mensajes fijos
  bloque16 k{}, opc{};               // las claves del abonado
  bool cp = true;                    // de reposo vuelve con CONTROL PLANE SERVICE REQUEST; si no, con SERVICE REQUEST
  std::optional<double> snr_registro;   // SNR en los dos sentidos hasta que se duerme, y si entra por su cuenta; si no, la de canal
  int ping = 0;                      // bytes del ping que manda cada vez que entra por su cuenta, dentro del primer mensaje; 0: ninguno
  bool rai = false;                  // con cada paquete dice si espera más, para que la red lo suelte en cuanto acabe
  int calla = 0;                     // tras tantas subtramas sin nada que hacer pierde la cobertura: a reposo sin despedirse
  int corte = 0;                     // con canal: al empezar la bajada se queda sin señal estas subtramas, en los dos sentidos
  bool ndi_rar0 = false;             // otra lectura de TS 36.321 5.4.2.1: el Msg3 con la concesión del RAR cuenta como NDI 0
};

// Temporizadores que el eNB da al módem (RRCConnectionSetup-NB y SIB2), en subtramas
inline constexpr long SR_PROHIBIDO = 128 * 4 * 8;   // logicalChannelSR-ProhibitTimer pp128, periodo USS de 4 x 8
inline constexpr long CONTENCION = 4 * 16 * 16;     // mac-ContentionResolutionTimer: 4 periodos comunes de 16 x 16 o 16 de 16 x 4
// Solo con canal
inline constexpr long VENTANA_RAR = 2 * 16 * 16;    // ra-ResponseWindowSize: 2 periodos comunes de 16 x 16 u 8 de 16 x 4
inline constexpr int PREAMBULOS = 10;               // maxNumPreambleAttemptCE
inline constexpr long RENDIRSE = 60000;             // un acceso que dura más se da por fallido
inline constexpr long SIN_RED = 70000;              // con NAS de verdad: conectado y sin un solo turno

class ue {
 public:
  ue(const opciones_ue &o, FILE *registro)
      : o_(o), log_(registro), celda_(celda_dl::de(o.n_rb, o.prb, o.pci)), rx_(celda_, o.sib1_info, o.si_tbs, o.si_nsf),
        demod_(celda_), spt_(celda_.muestras()), con_canal_(o.canal.activo),
        ruidoso_(celda_, o.sib1_info, o.canal), ganancia_ul_(o.canal.doppler, o.canal.semilla * 2), azar_(o.canal.semilla) {
    if (!o.imsi.empty())
      nas_ = std::make_unique<nas_ue>(o.imsi, o.k, o.opc, o.cp, [this](bool mal, const std::string &m) {
        if (mal) error(m);
        else escribir("NAS: %s", m.c_str());
      });
    if (nas_) nas_->indicar_fin(o.rai);
    cerca(true);
  }

  // Un módem dormido entra por su cuenta, como si tuviera algo que mandar
  void despertar(long espera) {
    if (fase_ != fase::dormido) return;
    escribir("se despierta solo");
    por_su_cuenta_ = true;
    cerca(true);
    o_.desde = abs_ + espera;
    fase_ = fase::inicio;
  }

  // Una subtrama (abs = número absoluto, contado desde la primera que leyó el eNB) de lo que transmite el eNB
  void bajada(long abs, const int16_t *iq) {
    abs_ = abs;
    if (apagado_) return;
    if (!sincronizado_ && abs % 10 == 5) sincronizar(abs, iq);
    if (con_canal_) return bajada_con_canal(abs, iq);
    const auto dcis = rx_.subtrama(abs, iq, [this](uint16_t r) { return rmax(r); });
    for (const auto &d : dcis) dci(d);
    if (const auto b = rx_.npdsch()) bloque(*b);
    if (fase_ == fase::inicio && sincronizado_) preambulo(abs);
    plazos(abs);
    if (o_.desaparece && std::ranges::find(hitos_, "NAS_BAJADA") != hitos_.end()) {
      hito("APAGADO");
      apagado_ = true;
      tramos_.clear();
      fase_ = fase::fin;
      fin_en_ = abs + 45000;             // lo que tarda el eNB en darlo por perdido, y algo más
    }
  }

  // Suma a iq (n muestras I/Q desde la muestra absoluta desde) lo que transmite el UE
  void subida(int64_t desde, int16_t *iq, int n) {
    for (auto it = tramos_.begin(); it != tramos_.end();) {
      const int64_t largo = int64_t(it->iq.size() / 2);
      if (it->inicio + largo <= desde) { it = tramos_.erase(it); continue; }
      const int64_t a = std::max(desde, it->inicio), b = std::min(desde + n, it->inicio + largo);
      for (int64_t t = a; t < b; t++)
        for (int q = 0; q < 2; q++) {
          const int v = iq[2 * (t - desde) + q] + it->iq[size_t(2 * (t - it->inicio) + q)];
          iq[2 * (t - desde) + q] = int16_t(std::clamp(v, -32768, 32767));
        }
      ++it;
    }
  }

  // Lo mismo con canal: suma a y (n muestras complejas) la señal del UE tal como llega a la antena del eNB, sin ruido
  void subida_con_canal(int64_t desde, cf *y, int n) {
    // Es/N0 por tono de 15 kHz: A^2 N / (2 s^2), con N muestras por símbolo y s el ruido por componente
    if (abs_ < corte_hasta_) return;
    const double A = std::sqrt(2 * RUIDO_LSB * RUIDO_LSB * std::pow(10, (cerca_ ? *o_.snr_registro : o_.canal.snr_ul) / 10) / FFT);
    const double vueltas = o_.canal.cfo / (spt_ * 1000.0);
    const int64_t paso = spt_ / 8;                                   // el desvanecimiento se actualiza 8 veces por ms
    for (auto it = tramos_.begin(); it != tramos_.end();) {
      const int64_t largo = int64_t(it->x.size());
      if (it->inicio + largo <= desde) { it = tramos_.erase(it); continue; }
      const int64_t fin = std::min(desde + n, it->inicio + largo);
      for (int64_t t = std::max(desde, it->inicio); t < fin;) {
        const int64_t hasta = std::min(fin, (t / paso + 1) * paso);
        std::complex<double> g = A * ganancia_ul_.en(double(t / paso) / 8) * std::polar(1.0, 2 * std::numbers::pi * std::fmod(vueltas * double(t), 1.0));
        const std::complex<double> giro = std::polar(1.0, 2 * std::numbers::pi * vueltas);
        for (; t < hasta; t++, g *= giro) y[t - desde] += cf(g * std::complex<double>(it->x[size_t(t - it->inicio)]));
      }
      ++it;
    }
  }

  bool terminado() const { return fase_ == fase::fin && abs_ >= fin_en_; }

  // Hitos alcanzados, en orden
  std::string resumen() const {
    std::string s;
    for (const auto &h : hitos_) s += (s.empty() ? "" : " ") + h;
    return s;
  }

 private:
  enum class fase { inicio, rar, msg4, conectado, contencion, dormido, fin };

  struct tramo {
    int64_t inicio = 0;
    std::vector<int16_t> iq;
    std::vector<cf> x;               // con canal, en su lugar: de amplitud 1
  };
  struct sdu_mac {
    int lcid;
    std::vector<uint8_t> datos;
  };
  struct dl_pendiente {
    uint16_t rnti = 0;
    int recurso_ack = 0, ndi = 0;
  };

  void escribir(const char *f, ...) __attribute__((format(printf, 2, 3))) {
    if (!log_) return;
    fprintf(log_, "%7ld [%4ld.%ld] ", abs_, abs_ / 10 % 1024, abs_ % 10);
    va_list a;
    va_start(a, f);
    vfprintf(log_, f, a);
    va_end(a);
    fputc('\n', log_);
    fflush(log_);
  }
  static std::string hex(const uint8_t *p, size_t n) {
    static const char d[] = "0123456789abcdef";
    std::string s;
    for (size_t i = 0; i < n; i++) s += d[p[i] >> 4], s += d[p[i] & 15];
    return s;
  }
  static std::string hex(const std::vector<uint8_t> &v) { return hex(v.data(), v.size()); }
  void hito(const char *h) {   // del segundo acceso en adelante, con sufijo: RAR#2
    const std::string s = acceso_ > 1 ? h + ("#" + std::to_string(acceso_)) : h;
    if (std::find(hitos_.begin(), hitos_.end(), s) != hitos_.end()) return;
    hitos_.push_back(s);
    escribir("HITO %s", s.c_str());
  }
  void error(const std::string &m) {
    escribir("ERROR %s", m.c_str());
    if (errores_++ > 50 && !con_canal_) terminar();
  }
  void perdida(const std::string &m) { escribir("PERDIDA %s", m.c_str()); }
  // Fin de un acceso; si quedan más, vuelve a empezar desde reposo con otra identidad y otro preámbulo
  void terminar() {
    if (fase_ == fase::fin) return;
    if (con_canal_) resumir();
    else escribir("FIN del acceso %d, hitos: %s", acceso_, resumen().c_str());
    rx_.cancelar();
    if (nas_ || acceso_ < o_.veces) {
      acceso_++;
      fase_ = nas_ && nas_->registrado() ? fase::dormido : fase::inicio;
      if (fase_ == fase::dormido) {
        escribir("a dormir");
        cerca(false);
      }
      por_aviso_ = por_su_cuenta_ = false;
      o_.desde = abs_ + 2000;
      o_.semilla += 0x01010101;
      o_.preambulo = (o_.preambulo + 1) % 12;
      intentos_ = 0;
      tx_sn_ = rx_sn_ = 0;
      msg5_sn_ = nas2_sn_ = dl_ndi_ = sondeo_sn_ = -1;
      liberado_ = -1;
      liberado_contestado_ = false;
      ra_conectado_ = hay_nas3_ = ack_nas2_ = ack_nas3_ = false;
      reposo_desde_ = sr_vence_ = -1;
      nas3_sn_ = -1;
      intentos_cr_ = 0;
      ultimo_turno_ = 0;
      ul_ndi_ = 0;
      debe_estado_ = nack_dado_ = dl_ok_ = false;
      malo_ = 0;
      perdido_.clear();
      cola_.clear();
      parcial_.clear();
      ul_tb_.clear();
      return;
    }
    fase_ = fase::fin;
    fin_en_ = abs_ + 300;
  }

  // La NPSS (subtrama 5) confirma que las muestras de bajada están alineadas como se supone
  void sincronizar(long abs, const int16_t *iq) {
    const double q = correlacion_npss(demod_(iq, 5));
    if (q < 0.95) {
      if (abs > 200) error("la NPSS no aparece donde se espera");
      return;
    }
    sincronizado_ = true;
    escribir("sincronizado: correlación NPSS %.4f", q);
  }

  // R_max del espacio de búsqueda donde se espera cada RNTI; 0 = ese RNTI no es nuestro
  int rmax(uint16_t r) const {
    if (fase_ == fase::rar && r == ra_rnti_) return o_.rmax_css;
    if (fase_ == fase::msg4 && r == tc_rnti_) return o_.rmax_css;
    if (fase_ == fase::conectado && r == tc_rnti_) return o_.rmax_uss;
    if (fase_ == fase::contencion && r == crnti_) return o_.rmax_css;   // TS 36.213 tabla 16.5.1-4
    return 0;
  }

  // ---- Con canal ----
  void bajada_con_canal(long abs, const int16_t *iq) {
    if (corte_hasta_ && abs >= corte_hasta_) {
      escribir("vuelve la señal");
      corte_hasta_ = 0;
      cerca(cerca_);
    }
    std::erase_if(subidas_, [=](const auto &s) { return s.second < abs - 1; });
    if (nas_ && !ciclo_)
      if (const auto si = ruidoso_.leer_si(abs, iq, o_.si_tbs, o_.si_nsf)) leer_sib2(*si);
    // Semidúplex: no oye mientras transmite ni en la subtrama anterior ni en la siguiente
    const bool sordo = std::ranges::any_of(subidas_, [=](const auto &s) { return s.first <= abs + 1; });
    if (const auto d = ruidoso_.subtrama(abs, iq, donde_busca(abs), sordo)) dci(*d);
    if (const auto b = ruidoso_.npdsch()) bloque(*b);
    if (fase_ == fase::inicio && sincronizado_ && (!nas_ || ciclo_)) preambulo(abs);
    plazos_con_canal(abs);
  }

  busqueda donde_busca(long abs) const {
    if (abs < mira_desde_) return {};
    const int css = o_.rmax_css * o_.g_css, uss = o_.rmax_uss * o_.g_uss;
    switch (fase_) {
      case fase::rar: return {ra_rnti_, o_.rmax_css, css, 0};
      case fase::msg4: return {tc_rnti_, o_.rmax_css, css, 0};
      case fase::contencion: return {crnti_, o_.rmax_css, css, 0};
      case fase::conectado: return {tc_rnti_, o_.rmax_uss, uss, uss / 4};
      case fase::dormido: return {P_RNTI, rmax_aviso_, 10 * ciclo_, turno_aviso_, true};
      default: return {};
    }
  }

  void cerca(bool si) {
    cerca_ = si && o_.snr_registro;
    ruidoso_.senal(cerca_ ? *o_.snr_registro : o_.canal.snr_dl);
  }

  // ---- Avisos (paging) ----
  // Del SIB2, lo que dice cuándo escucha un módem dormido: ciclo, nB y repeticiones (TS 36.331, UPER)
  void leer_sib2(const std::vector<uint8_t> &m) {
    lector l{m};
    if (l.bits(3)) return error("lo que hay en el sitio del SIB2 es otra cosa");   // c1, systemInformation-r13, r13
    l.bits(2 + 5);                                                   // opcionales y cuántos SIB van
    if (l.bits(4)) return error("el primer SIB no es el SIB2");
    l.bits(1 + 2 + 1 + 1 + 1);                                       // extensión y opcionales, hasta rach-ConfigCommon
    const bool fallo_conexion = l.bits(1);
    l.bits(4 + 2 + 4);
    for (uint32_t n = l.bits(2) + 1; n; n--) l.bits(3 + 3);
    l.bits((fallo_conexion ? 4 : 0) + 2);                            // connEstFailOffset y modificationPeriodCoeff
    const int T = 128 << l.bits(2), nb = int(l.bits(4)), rep = int(l.bits(4));
    if (nb > 12 || rep > 11) return error("pcch-Config reservada en el SIB2");
    // TS 36.304 7.1 y 7.2. nB va de 4T (0) a T/1024 (12)
    static constexpr int SF[3][4] = {{9}, {4, 9}, {0, 4, 5, 9}};
    const int Ns = nb < 2 ? 4 >> nb : 1, N = nb <= 2 ? T : std::max(1, T >> (nb - 2)), id = nas_->ue_id();
    turno_aviso_ = 10 * (T / N * (id % N)) + SF[Ns / 2][id / N % Ns];
    rmax_aviso_ = 1 << rep;
    ciclo_ = T;
    escribir("SIB2: ciclo de avisos de %d tramas, nB %d, R_max %d: el módem %d escucha en la subtrama %d del ciclo", T, nb,
             rmax_aviso_, id, turno_aviso_);
  }

  void dci_aviso(const receptor_bajada::dci_completa &d) {           // DCI N2 con el P-RNTI (TS 36.212 6.4.3.3)
    const uint32_t b = d.dci.bits;
    if (!(b >> 14 & 1)) return escribir("indicación directa: %02x", b >> 6 & 0xff);
    const int i_sf = int(b >> 11 & 7), mcs = int(b >> 7 & 15), i_rep = int(b >> 3 & 15);
    const int tbs = mcs < 13 ? TBS_BAJADA[mcs][i_sf] : 0;
    escribir("AVISO: DCI N2 (%ld..%ld, R %d): I_SF %d, MCS %d, rep %d -> TBS %d", d.inicio, d.fin, d.r, i_sf, mcs, N_REP_BAJADA[i_rep], tbs);
    if (!tbs) return error("tamaño de bloque del aviso no permitido");
    ruidoso_.esperar(P_RNTI, d.fin, 0, N_SF_BAJADA[i_sf], N_REP_BAJADA[i_rep], tbs, false);
  }

  void aviso(const std::vector<uint8_t> &m) {                        // PCCH-Message-NB (TS 36.331 6.2.2)
    lector l{m};
    if (l.bits(1)) return error("mensaje PCCH de extensión");
    const bool lista = l.bits(1);
    l.bits(3);
    bool mio = false;
    const uint32_t n = lista ? l.bits(4) + 1 : 0;
    for (uint32_t i = 0; i < n; i++) {
      if (l.bits(2)) return error("registro del aviso con extensiones");
      if (l.bits(1)) return error("aviso con IMSI: el módem tiene S-TMSI");
      const uint8_t mmec = uint8_t(l.bits(8));
      const uint32_t m_tmsi = l.bits(32);
      mio |= mmec == nas_->mmec() && m_tmsi == nas_->m_tmsi();
    }
    if (l.n > 8 * m.size()) return error("aviso cortado");
    while (l.n < 8 * m.size()) if (l.bits(1)) return error("relleno del aviso distinto de cero");
    escribir("AVISO: %u módems%s", n, mio ? ", y uno soy yo" : "");
    if (!mio) return;
    hito("AVISADO");
    por_aviso_ = true;
    o_.desde = abs_ + 8;
    fase_ = fase::inicio;
  }

  // Otro preámbulo, al azar, en la próxima ocasión (TS 36.321 5.1.4 y 5.1.5)
  void otro_preambulo(const char *por_que) {
    perdida(por_que);
    ruidoso_.cancelar();
    if (++intentos_ >= PREAMBULOS) {
      perdida("diez preámbulos sin entrar");
      return terminar();
    }
    o_.preambulo = int(azar_() % 12);
    o_.desde = abs_ + 8;
    fase_ = fase::inicio;
  }

  void plazos_con_canal(long abs) {
    if (fase_ == fase::fin) return;
    if (liberado_ >= 0) {
      if (liberado_contestado_ || abs - liberado_ > 1000) terminar();
      return;
    }
    if (fase_ == fase::rar && abs > fin_preambulo_ + 4 + VENTANA_RAR && !ruidoso_.esperando()) return otro_preambulo("sin RAR");
    if (fase_ == fase::msg4 && abs > plazo_cr_ && !ruidoso_.esperando()) return otro_preambulo("sin Msg4");
    if (fase_ == fase::contencion && abs > plazo_cr_) return otro_preambulo("sin resolución de la contención");
    if (fase_ == fase::conectado) {
      am_.plazos(abs);
      if (am_.agotado()) {
        perdida("RLC llega al máximo de reenvíos: conexión rota");
        return terminar();
      }
      // Con algo que mandar y sin turno, acceso aleatorio (TS 36.321 5.4.4). La norma no lo repite sin datos nuevos si
      // retxBSR-Timer es infinito, como aquí; este sí
      if (!am_.pendiente() && !am_.debe_estado()) sr_vence_ = -1;
      else if (sr_vence_ < 0) sr_vence_ = abs + SR_PROHIBIDO;
      else if (abs >= sr_vence_) {
        sr_vence_ = -1;
        ra_conectado_ = true;
        n_.ra++;
        intentos_ = 0;
        otro_preambulo("sin turno: acceso estando conectado");
        return;
      }
      // Ni un turno en más de un minuto, que es lo que el eNB deja pasar sin preguntar: la red lo ha soltado y no lo sabe
      if (nas_ && abs - ultima_dci_ > SIN_RED) {
        perdida("más de un minuto sin noticias de la red: a reposo");
        return terminar();
      }
      if (nas_ && o_.calla && ack_nas2_ && !am_.pendiente() && abs - n_.nas > o_.calla) {
        escribir("pierde la cobertura: a reposo sin despedirse");
        return terminar();
      }
      if (!nas_ && ack_nas2_ && abs - n_.nas > 10000) {
        perdida("no llega la liberación");
        return terminar();
      }
    }
    if (n_.inicio >= 0 && !(nas_ && ack_nas2_) && abs - n_.inicio > RENDIRSE) {
      perdida("un minuto sin acabar");
      terminar();
    }
  }

  // Una línea por acceso, para tools/ue-canal.py. Los tiempos, en subtramas desde el primer preámbulo; -1, no llegó
  void resumir() {
    static const char *const ETAPA[] = {"RAR", "RAR", "MSG4", "CONECTADO", "CONTENCION", "DORMIDO", "FIN"};
    auto desde = [this](long t) { return t < 0 ? -1 : t - n_.inicio; };
    escribir("RESUMEN acceso=%d ok=%d etapa=%s preambulos=%d msg4=%ld nas=%ld fin=%ld bajada_perdida=%d subida_repetida=%d "
             "rlc=%d ra=%d falsas=%d", acceso_, ack_nas2_, ack_nas2_ ? "FIN" : ra_conectado_ ? "REENTRADA" : ETAPA[int(fase_)], n_.preambulos, desde(n_.msg4),
             desde(n_.nas), desde(abs_), n_.bajada, n_.subida, am_.reenvios(), n_.ra, ruidoso_.inventadas());
    n_ = {};
    am_ = rlc_am{};
    nas2_puesto_ = msg4_perdido_ = false;
    mira_desde_ = 0;
    ruidoso_.cancelar();
    o_.preambulo = int(azar_() % 12);
  }

  void bloque_perdido(const receptor_bajada::bloque &b) {
    n_.bajada++;
    perdida("NPDSCH del RNTI " + std::to_string(b.rnti) + " en " + std::to_string(b.inicio) + ".." + std::to_string(b.fin));
    if (fase_ == fase::dormido) return;
    if (fase_ == fase::msg4) msg4_perdido_ = true;   // sin contención resuelta no se contesta (TS 36.321 5.3.2.2)
    if (fase_ != fase::conectado) return;
    if (dl_.ndi == dl_ndi_ && dl_ok_) return enviar_ack(b.fin, true);   // ya lo tenía
    dl_ndi_ = dl_.ndi;
    dl_ok_ = false;
    enviar_ack(b.fin, false);
  }

  void rlc_con_canal(const std::vector<uint8_t> &d) {
    const rlc_am::recibido r = am_.recibir(d, abs_);
    escribir("RLC %s: %s%s", r.estado ? "estado" : "datos", hex(d).c_str(), r.repetida ? " (repetida)" : "");
    if (r.mal) error("PDU RLC mal formada");
    if (o_.corte && !r.estado && cortado_ != acceso_) {
      escribir("CORTE: %d subtramas sin señal", o_.corte);
      cortado_ = acceso_;
      corte_hasta_ = abs_ + o_.corte;
      ruidoso_.senal(-60);
    }
    for (int e : r.confirmados) {
      if (e == 0) hito("RLC_ACK_MSG5");
      if (nas_) {                                                    // hecho: el registro entero, o la vuelta de reposo
        if (e != (vuelve_ ? 0 : 1)) continue;
        ack_nas2_ = true;
        n_.nas = abs_;
        continue;
      }
      if (e != 1) continue;
      hito("RLC_ACK_NAS");
      ack_nas2_ = true;
      n_.nas = abs_;
      if (!o_.espera_release) terminar();
    }
    for (const auto &m : r.sdus) rrc_bajada(m);
  }

  std::vector<uint8_t> tb_con_canal(size_t n) {
    std::vector<sdu_mac> sdu;
    size_t ocupado = 2;                                              // informe de búfer; cada SDU, hasta 3 de cabecera
    if (n > ocupado + 3)
      if (auto e = am_.estado(n - ocupado - 3)) {
        ocupado += e->size() + 3;
        sdu.push_back({3, std::move(*e)});
      }
    if (n > ocupado + 3)
      if (auto d = am_.datos(n - ocupado - 3, abs_)) {
        hito("MSG5");
        sdu.push_back({3, std::move(*d)});
      }
    std::vector<uint8_t> t = componer_mac(n, sdu, indice_bsr(am_.pendiente()));
    if (t.empty()) t = componer_mac(n, sdu, -1);
    if (t.empty()) error("el bloque concedido no admite ni lo imprescindible");
    if (liberado_ >= 0) liberado_contestado_ = true;
    return t;
  }

  // Un preámbulo NPRACH de formato 0 con una repetición (TS 36.211 10.1.6): cuatro grupos de 1,4 ms con salto de tono
  void preambulo(long abs) {
    long inicio = std::max(o_.desde, abs + 8);
    inicio += (o_.nprach_inicio - inicio % o_.nprach_periodo + o_.nprach_periodo) % o_.nprach_periodo;
    const int n0 = o_.preambulo, base = n0 / 12 * 12, a0 = n0 % 12, a1 = a0 ^ 1, a2 = a1 < 6 ? a1 + 6 : a1 - 6,
              a3 = a2 ^ 1;
    const int salto[4] = {a0, a1, a2, a3};
    const int grupo = 336 * spt_ / 240;
    const double f_ul = o_.n_rb == 6 ? 457.5e3 : 1807.5e3, fs = spt_ * 1000.0;
    tramo t;
    t.inicio = inicio * spt_ + o_.retardo * spt_ / SUBTRAMA;
    if (con_canal_) t.x.resize(size_t(4 * grupo));
    else t.iq.resize(size_t(2 * 4 * grupo));
    for (int g = 0; g < 4; g++) {
      const double f = f_ul + ((base + salto[g]) % 48 - 24 + 0.5) * 3750, cp = grupo / 21.0;   // prefijo: 66,7 us
      for (int i = 0; i < grupo; i++) {
        const double ph = 2 * std::numbers::pi * std::fmod(f * (i - cp) / fs, 1.0);
        if (con_canal_) { t.x[size_t(g * grupo + i)] = std::polar(1.f, float(ph)); continue; }
        t.iq[size_t(2 * (g * grupo + i))] = int16_t(std::lrint(o_.amplitud * std::cos(ph)));
        t.iq[size_t(2 * (g * grupo + i) + 1)] = int16_t(std::lrint(o_.amplitud * std::sin(ph)));
      }
    }
    tramos_.push_back(std::move(t));
    ra_rnti_ = uint16_t(1 + inicio / 10 % 1024 / 4);
    fin_preambulo_ = inicio + 5;
    fase_ = fase::rar;
    if (con_canal_) {
      subidas_.emplace_back(inicio, fin_preambulo_);
      mira_desde_ = fin_preambulo_ + 4;                              // TS 36.321 5.1.4
      if (n_.inicio < 0) n_.inicio = inicio;
      n_.preambulos++;
    }
    escribir("preámbulo en la subtrama %ld, subportadora %d, RA-RNTI %u", inicio, n0, ra_rnti_);
    hito("PREAMBULO");
    if (ra_conectado_) hito("RA_CONECTADO");
  }

  // ---- DCI ----
  void dci(const receptor_bajada::dci_completa &d) {
    const uint16_t r = d.dci.rnti;
    if (r == P_RNTI) return dci_aviso(d);
    if (!rmax(r)) {
      escribir("DCI ajena: RNTI %04x bits %06x en %ld", r, d.dci.bits, d.inicio);
      return;
    }
    ultima_dci_ = d.fin;
    const uint32_t b = d.dci.bits;
    const bool n1 = b >> 22 & 1;
    if (con_canal_) {                       // ya viene de su espacio de búsqueda y oída entera
      if (n1) return dci_bajada(d, b);
      if (fase_ == fase::rar) return error("DCI N0 con el RA-RNTI");
      return dci_subida(d, b);
    }
    comprobar_oido("la DCI", d.inicio, d.fin);
    for (const auto &[a, z] : subidas_)   // TS 36.213 16.6: ni hasta 3 ms después de transmitir se mira el NPDCCH
      if (d.inicio > z + 1 && d.inicio <= z + 3) escribir("aviso: DCI en los 3 ms siguientes a una subida");
    if (!en_busqueda(d)) return;
    if (n1) dci_bajada(d, b);
    else if (fase_ == fase::rar) error("DCI N0 con el RA-RNTI");
    else dci_subida(d, b);
  }

  // El UE es semidúplex (TS 36.211, tipo B): no oye mientras transmite ni la subtrama anterior ni la siguiente
  void comprobar_oido(const char *que, long desde, long hasta) {
    for (const auto &[a, z] : subidas_)
      if (desde <= z + 1 && hasta >= a - 1)
        error(std::string("el eNB envía ") + que + " (" + std::to_string(desde) + ".." + std::to_string(hasta) +
              ") mientras el UE transmite (" + std::to_string(a) + ".." + std::to_string(z) + ")");
  }

  // Las DCI empiezan en un candidato de su espacio de búsqueda (TS 36.213 16.6): un UE no mira en otro sitio
  bool en_busqueda(const receptor_bajada::dci_completa &d) {
    const bool uss = fase_ == fase::conectado;
    const long T = long(uss ? o_.rmax_uss * o_.g_uss : o_.rmax_css * o_.g_css), desp = uss ? T / 4 : 0;
    const long k0 = (d.inicio - desp + 10 * T) / T * T - 10 * T + desp;
    const int n = rx_.nb_entre(k0, d.inicio);
    if (n % d.r == 0 && n < (uss ? o_.rmax_uss : o_.rmax_css)) return true;
    escribir("aviso: DCI del RNTI %04x fuera de nuestro espacio de búsqueda, no se ve (empieza en %ld, %d subtramas NB "
             "tras k0 %ld, R %d)", d.dci.rnti, d.inicio, n, k0, d.r);
    return false;
  }

  void dci_bajada(const receptor_bajada::dci_completa &d, uint32_t b) {
    static constexpr int K0[8] = {0, 4, 8, 12, 16, 32, 64, 128}, K0_G[8] = {0, 16, 32, 64, 128, 256, 512, 1024};
    if (b >> 21 & 1) { error("orden NPDCCH inesperada"); return; }
    if (fase_ == fase::contencion) { escribir("DCI N1 durante la contención: no la resuelve (TS 36.321 5.1.5)"); return; }
    const int retardo = int(b >> 18 & 7), i_sf = int(b >> 15 & 7), mcs = int(b >> 11 & 15), i_rep = int(b >> 7 & 15);
    const int tbs = mcs < 13 ? TBS_BAJADA[mcs][i_sf] : 0;
    dl_.rnti = d.dci.rnti;
    dl_.ndi = int(b >> 6 & 1);
    dl_.recurso_ack = int(b >> 2 & 15);
    escribir("DCI N1 RNTI %04x (%ld..%ld, R %d): retardo %d, I_SF %d, MCS %d, rep %d, NDI %d, ACK %d -> TBS %d",
             d.dci.rnti, d.inicio, d.fin, d.r, retardo, i_sf, mcs, N_REP_BAJADA[i_rep], dl_.ndi, dl_.recurso_ack, tbs);
    if (!tbs) { error("tamaño de bloque de bajada no permitido"); return; }
    if (con_canal_) {
      const bool sumar = fase_ == fase::msg4 ? msg4_perdido_ : fase_ == fase::conectado && dl_.ndi == dl_ndi_ && !dl_ok_;
      ruidoso_.esperar(d.dci.rnti, d.fin, (o_.rmax_css < 128 ? K0 : K0_G)[retardo], N_SF_BAJADA[i_sf], N_REP_BAJADA[i_rep], tbs, sumar);
      return;
    }
    if (rx_.esperando()) error("llega una DCI con un NPDSCH sin recibir");
    rx_.esperar(d.dci.rnti, d.fin, (o_.rmax_css < 128 ? K0 : K0_G)[retardo], N_SF_BAJADA[i_sf], N_REP_BAJADA[i_rep], tbs);
  }

  void dci_subida(const receptor_bajada::dci_completa &d, uint32_t b) {
    static constexpr int K0[4] = {8, 16, 32, 64}, N_RU[8] = {1, 2, 3, 4, 5, 6, 8, 10};
    static constexpr int I_TBS[11] = {0, 2, 1, 3, 4, 5, 6, 7, 8, 9, 10};
    const int sc = int(b >> 16 & 63), i_ru = int(b >> 13 & 7), retardo = int(b >> 11 & 3), mcs = int(b >> 7 & 15),
              rv = int(b >> 6 & 1), i_rep = int(b >> 3 & 7), ndi = int(b >> 2 & 1);
    if (sc > 11 || mcs > 10) { error("concesión de subida no soportada (sc " + std::to_string(sc) + ", MCS " + std::to_string(mcs) + ")"); return; }
    const int tbs = TBS_SUBIDA[I_TBS[mcs]][i_ru];
    const long inicio = d.fin + K0[retardo] + 1;
    escribir("DCI N0 RNTI %04x (%ld..%ld, R %d): sc %d, I_RU %d, retardo %d, MCS %d, rv %d, rep %d, NDI %d -> TBS %d, en %ld",
             d.dci.rnti, d.inicio, d.fin, d.r, sc, i_ru, retardo, mcs, rv, 1 << i_rep, ndi, tbs, inicio);
    if (!tbs) { error("tamaño de bloque de subida no permitido"); return; }
    npusch p;
    p.formato = 1;
    p.tono = sc;
    p.qm = mcs < 2 ? 1 : 2;
    p.n_ru = N_RU[i_ru];
    p.rep = 1 << i_rep;
    p.rv = rv ? 2 : 0;
    p.rnti = tc_rnti_;
    if (fase_ == fase::msg4) {   // retransmisión del Msg3
      enviar(inicio + (o_.fallo == "desfase"), p, ul_tb_);
      return;
    }
    if (fase_ == fase::contencion) {
      if (ndi == ul_ndi_) {   // TS 36.321 5.4.2.1: sin NDI nuevo es una retransmisión del Msg3, no resuelve nada
        escribir("contención: concesión sin NDI nuevo");
        if (int(ul_tb_.size()) != tbs / 8) return;
        plazo_cr_ = inicio + p.subtramas() + CONTENCION;
        enviar(inicio, p, ul_tb_);
        return;
      }
      fase_ = fase::conectado;
      ra_conectado_ = false;
      tc_rnti_ = p.rnti = crnti_;   // el TC-RNTI del acceso se descarta
      hito("CONTENCION_OK");
    }
    ultimo_turno_ = abs_;
    sr_vence_ = -1;
    if (ndi != ul_ndi_) {
      ul_tb_ = construir_tb(tbs / 8);
      ul_ndi_ = ndi;
      if (ul_tb_.empty()) return;
    } else {
      escribir("retransmisión de subida");
      n_.subida++;
      if (int(ul_tb_.size()) != tbs / 8) { error("retransmisión con otro tamaño"); return; }
    }
    enviar(inicio, p, ul_tb_);
  }

  // ---- Transmisión NPUSCH ----
  // Genera la señal, la pone en la cola de subida y avisa si llega tarde o pisa el NPRACH
  void emitir(long inicio, npusch p, std::span<const uint8_t> bits) {
    p.pci = o_.pci;
    p.trama = int(inicio / 10 % 1024);
    p.subtrama = int(inicio % 10);
    if (inicio < abs_ + 4) error("subida concedida demasiado pronto: " + std::to_string(inicio));
    // Un UE real aplazaría las subtramas que pisan el NPRACH (TS 36.211 10.1.3.6) y este no: se da por error. Solo lo
    // pisan los tonos de 15 kHz en que caen sus doce subportadoras de 3,75: del 0 al 2
    for (long s = inicio; p.tono < 3 && s < inicio + p.subtramas(); s++)
      if ((s - o_.nprach_inicio + o_.nprach_periodo) % o_.nprach_periodo < 6) {
        error("la subida concedida pisa el NPRACH en " + std::to_string(s));
        break;
      }
    subidas_.emplace_back(inicio, inicio + p.subtramas() - 1);
    mira_desde_ = inicio + p.subtramas() + 3;                        // TS 36.213 16.6: hasta 3 ms después no mira el NPDCCH
    std::vector<cf> x = transmitir(p, bits);
    if (con_canal_) {
      if (o_.n_rb == 6) x = a_1920(x);
      tramos_.push_back({inicio * spt_ + o_.retardo * spt_ / SUBTRAMA, {}, std::move(x)});
      return;
    }
    std::vector<int16_t> iq(2 * x.size());
    for (size_t i = 0; i < x.size(); i++) {
      iq[2 * i] = int16_t(std::lrint(o_.amplitud * x[i].real()));
      iq[2 * i + 1] = int16_t(std::lrint(o_.amplitud * x[i].imag()));
    }
    if (o_.pierde && p.formato == 1 && fase_ == fase::conectado && ++datos_subidos_ % o_.pierde == 0) {
      escribir("esta subida se pierde");
      return;
    }
    if (o_.n_rb == 6) iq = a_1920(iq);
    tramos_.push_back({inicio * spt_ + o_.retardo * spt_ / SUBTRAMA, std::move(iq), {}});
  }

  long datos_subidos_ = 0;

  void enviar(long inicio, const npusch &p, const std::vector<uint8_t> &bytes) {
    std::vector<uint8_t> bits;
    for (uint8_t c : bytes)
      for (int i = 7; i >= 0; i--) bits.push_back((c >> i) & 1);
    emitir(inicio, p, bits);
    escribir("NPUSCH formato 1 en %ld: %d subtramas, tono %d, RNTI %04x, datos %s", inicio, p.subtramas(), p.tono, p.rnti,
             hex(bytes).c_str());
  }

  // HARQ-ACK (formato 2) en el recurso que dijo la DCI (TS 36.213 16.4.2): tono 0..3 y k0
  void enviar_ack(long fin_dl, bool ack) {
    static constexpr int K0[4] = {13, 15, 17, 18};
    npusch p;
    p.formato = 2;
    p.tono = dl_.recurso_ack % 4;
    p.rnti = tc_rnti_;
    p.rep = 1;
    const long inicio = fin_dl + K0[dl_.recurso_ack / 4];
    const uint8_t bit = ack;
    emitir(inicio, p, std::span<const uint8_t>(&bit, 1));
    escribir("%s en %ld (tono %d)", ack ? "ACK" : "NACK", inicio, p.tono);
  }

  // ---- Bloques de bajada ----
  void bloque(const receptor_bajada::bloque &b) {
    if (!b.ok) {
      if (con_canal_) return bloque_perdido(b);
      error("NPDSCH no decodificado (RNTI " + std::to_string(b.rnti) + ", desde " + std::to_string(b.inicio) + ")");
      return;
    }
    escribir("NPDSCH RNTI %04x en %ld..%ld (SI saltadas %d): %s", b.rnti, b.inicio, b.fin, b.si_excluidas, hex(b.tb).c_str());
    comprobar_oido("el NPDSCH", b.inicio, b.fin);
    if (fase_ == fase::rar && b.rnti == ra_rnti_) rar(b);
    else if (fase_ == fase::msg4 && b.rnti == tc_rnti_) msg4(b);
    else if (fase_ == fase::conectado && b.rnti == tc_rnti_) datos(b);
    else if (fase_ == fase::dormido && b.rnti == P_RNTI) aviso(b.tb);
  }

  // Respuesta de acceso aleatorio (TS 36.321 6.1.5 y 6.2.3)
  void rar(const receptor_bajada::bloque &b) {
    const std::vector<uint8_t> &t = b.tb;
    size_t i = 0;
    std::vector<int> rapid;
    for (bool sigue = true; sigue && i < t.size();) {
      const uint8_t h = t[i++];
      sigue = h & 0x80;
      if (h & 0x40) rapid.push_back(h & 0x3f);
    }
    for (size_t j = 0; j < rapid.size() && i + 6 * (j + 1) <= t.size(); j++) {
      if (rapid[j] != o_.preambulo) continue;
      const uint8_t *r = &t[i + 6 * j];
      const int ta = (r[0] & 0x7f) << 4 | r[1] >> 4, g = (r[1] & 0x0f) << 11 | r[2] << 3 | r[3] >> 5;
      tc_rnti_ = uint16_t(r[4] << 8 | r[5]);
      const int espaciado = g >> 14, sc = g >> 8 & 63, retardo = g >> 6 & 3, i_rep = g >> 3 & 7, mcs = g & 7;
      static constexpr int K0[4] = {12, 16, 32, 64};
      escribir("RAR: TA %d, TC-RNTI %04x, concesión: espaciado %d, sc %d, retardo %d, rep %d, MCS %d", ta, tc_rnti_,
               espaciado, sc, retardo, 1 << i_rep, mcs);
      hito("RAR");
      if (ra_conectado_) hito("RAR_CONECTADO");
      if (espaciado != 1 || sc > 11 || mcs > 2) { error("concesión del Msg3 no soportada"); return; }
      npusch p;
      p.formato = 1;
      p.tono = sc;
      p.qm = mcs == 0 ? 1 : 2;
      p.n_ru = mcs == 0 ? 4 : mcs == 1 ? 3 : 1;
      p.rep = 1 << i_rep;
      p.rv = 0;
      p.rnti = tc_rnti_;
      if (ra_conectado_) {   // Msg3 de un UE conectado (TS 36.321 5.1.4): elemento C-RNTI e informe de búfer, 88 bits
        size_t queda = 0;
        for (const auto &d : cola_) queda += d.datos.size() - d.enviado + 2;
        ul_tb_ = {0x20 | 27, 0x20 | 29, 31, uint8_t(crnti_ >> 8), uint8_t(crnti_), uint8_t(indice_bsr(queda)), 0, 0, 0, 0, 0};
        if (o_.ndi_rar0) ul_ndi_ = 0;
        const long t = b.fin + K0[retardo] + 1;
        fase_ = fase::contencion;
        plazo_cr_ = t + p.subtramas() + CONTENCION;
        enviar(t, p, ul_tb_);
        hito("MSG3_CRNTI");
        return;
      }
      // Msg3 (TS 36.321 6.1.3.10): subcabecera CCCH, informe de volumen y potencia, y RRCConnectionRequest-NB
      ul_tb_ = {0x00, 0x3a, 0x22, 0x24, 0x68, 0xac, 0xf1, 0x34, 0x40, 0x00, 0x00};
      if (o_.semilla)   // otra identidad aleatoria: la contención debe devolver exactamente la que se mandó
        for (int k = 0; k < 4; k++) ul_tb_[size_t(3 + k)] ^= uint8_t(o_.semilla >> (8 * k));
      // El RRCConnectionRequest-NB empieza en el byte 2: identidad en los bits 7 a 46 (el 6 dice cuál) y causa en 47 a 49
      auto poner = [this](int bit, int ancho, uint32_t v) {
        for (int k = 0; k < ancho; k++) {
          uint8_t &o = ul_tb_[size_t(2 + (bit + k) / 8)];
          const int d = 7 - (bit + k) % 8;
          o = uint8_t((o & ~(1 << d)) | (v >> (ancho - 1 - k) & 1) << d);
        }
      };
      const bool en_red = nas_ && nas_->registrado(), con_stmsi = nas_ ? en_red : o_.stmsi && acceso_ % 2 == o_.stmsi - 1;
      const uint8_t mmec = en_red ? nas_->mmec() : MMEC;
      const uint32_t m_tmsi = en_red ? nas_->m_tmsi() : M_TMSI + uint32_t(acceso_);
      if (con_stmsi) {
        poner(6, 1, 0);
        poner(7, 8, mmec);
        poner(15, 32, m_tmsi);
      }
      if (en_red) poner(47, 3, por_aviso_ ? 0 : 2);                  // mt-Access o mo-Data
      else if (o_.causa >= 0) poner(47, 3, uint32_t(o_.causa));
      if (con_stmsi) escribir("IDENTIDAD s-tmsi %02x%08x", mmec, m_tmsi);
      else escribir("IDENTIDAD aleatoria");
      ul_ndi_ = 0;
      const long inicio = b.fin + K0[retardo] + 1;
      fase_ = fase::msg4;
      plazo_ = inicio + p.subtramas() + 1500;
      plazo_cr_ = inicio + p.subtramas() + CONTENCION;
      msg4_perdido_ = false;
      if (o_.fallo == "mudo") { escribir("control negativo: no se envía el Msg3"); return; }
      enviar(inicio + (o_.fallo == "desfase"), p, ul_tb_);
      hito("MSG3");
      return;
    }
    escribir("RAR para otro preámbulo");
  }

  // PDU MAC de bajada (TS 36.321 6.1.2): subcabeceras R/F2/E/LCID y cargas
  struct pdu_mac {
    std::vector<std::vector<uint8_t>> cr;
    std::vector<sdu_mac> sdu;
    bool ok = true;
  };
  static pdu_mac leer_mac(const std::vector<uint8_t> &t) {
    struct cab { int lcid, largo; };
    std::vector<cab> c;
    pdu_mac r;
    size_t i = 0;
    for (bool sigue = true; sigue;) {
      if (i >= t.size()) { r.ok = false; return r; }
      const uint8_t h = t[i++];
      sigue = h & 0x20;
      const int lcid = h & 0x1f;
      int largo = -1;
      if (lcid == 28) largo = 6;          // identidad de contención
      else if (lcid == 29) largo = 1;     // avance temporal
      else if (lcid == 30 || lcid == 31) largo = 0;
      else if (sigue) {
        if (i >= t.size()) { r.ok = false; return r; }
        largo = t[i++];
        if (largo & 0x80) {
          if (i >= t.size()) { r.ok = false; return r; }
          largo = (largo & 0x7f) << 8 | t[i++];
        }
      }
      c.push_back({lcid, largo});
    }
    for (const auto &x : c) {
      const int largo = x.largo < 0 ? int(t.size() - i) : x.largo;
      if (i + size_t(largo) > t.size()) { r.ok = false; return r; }
      std::vector<uint8_t> d(t.begin() + long(i), t.begin() + long(i) + largo);
      i += size_t(largo);
      if (x.lcid == 28) r.cr.push_back(d);
      else if (x.lcid < 11) r.sdu.push_back({x.lcid, d});
    }
    return r;
  }

  void msg4(const receptor_bajada::bloque &b) {
    const pdu_mac m = leer_mac(b.tb);
    if (!m.ok) { error("PDU MAC del Msg4 mal formada"); return; }
    if (m.cr.empty()) { escribir("bloque sin identidad de contención"); return; }
    const std::vector<uint8_t> &cr = m.cr[0];
    if (!std::equal(cr.begin(), cr.end(), ul_tb_.begin() + 2)) {
      if (con_canal_) return otro_preambulo("contención: entró otro módem");
      error("contención: llegó " + hex(cr) + " y se mandó " + hex(ul_tb_.data() + 2, 6));
      return;
    }
    hito("CR_OK");
    crnti_ = tc_rnti_;
    for (const auto &s : m.sdu)
      if (s.lcid == 0) escribir("RRCConnectionSetup-NB: %s", hex(s.datos).c_str());
    hito("MSG4");
    if (o_.fallo == "nack" && !nack_dado_) {
      nack_dado_ = true;
      enviar_ack(b.fin, false);
      escribir("control negativo: NACK al Msg4; debe repetirse");
      return;
    }
    if (o_.fallo == "sinack" && !nack_dado_) {
      nack_dado_ = true;
      escribir("sinack: el ACK del Msg4 no sale al aire");
    } else {
      enviar_ack(b.fin, true);
    }
    hito("ACK_MSG4");
    fase_ = fase::conectado;
    if (con_canal_) {
      n_.msg4 = abs_;
      vuelve_ = nas_ && nas_->registrado();
      const std::vector<uint8_t> ip = vuelve_ && por_su_cuenta_ && o_.ping ? nas_->ping(size_t(o_.ping)) : std::vector<uint8_t>{};
      if (!ip.empty()) escribir("NAS: manda un ping de %zu bytes", ip.size());
      const std::vector<uint8_t> nas = nas_ ? nas_->inicial(por_aviso_, ip) : nas1(o_.largo_nas, o_.esm);
      escribir("NAS de subida (Msg5): %s", hex(nas).c_str());
      am_.enviar(msg5(nas, o_.gummei), 0);
      return;
    }
    // El NDI de lo recibido con el TC-RNTI (el Msg4) no cuenta para el del C-RNTI (TS 36.321 5.3.2.2): el primer
    // bloque de datos es nuevo lleve el NDI que lleve (dl_ndi_ sigue en -1)
    plazo_ = b.fin + 20000;   // con NAS de 1400 bytes el recorrido pasa de 6 s
    if (o_.fallo == "rrcantes")
      for (int k : {8, 1, 3}) cola_.push_back({rrc_malo(k), 3});
    cola_.push_back({msg5(nas1(o_.largo_nas, o_.esm), o_.gummei), 0});
    if (o_.fallo == "rrcmalo")
      for (int k = 1; k <= 7; k++) cola_.push_back({rrc_malo(k), 3});
  }

  void datos(const receptor_bajada::bloque &b) {
    if (o_.fallo == "sordodl" && !nack_dado_ && dl_ndi_ >= 0) {   // como si no se hubiera oído: ni ACK ni NACK
      nack_dado_ = true;
      perdido_ = b.tb;
      perdido_ndi_ = dl_.ndi;
      escribir("sordodl: este bloque no se oye; debe repetirse con el mismo NDI");
      return;
    }
    if (o_.fallo == "nackdl" && !nack_dado_) {
      nack_dado_ = true;
      perdido_ = b.tb;
      perdido_ndi_ = dl_ndi_ = dl_.ndi;
      dl_ok_ = false;   // recibido pero sin descodificar (TS 36.321 5.3.2.2)
      enviar_ack(b.fin, false);
      escribir("NACK a los primeros datos de bajada; deben repetirse");
      return;
    }
    if (!perdido_.empty()) {   // lo siguiente tiene que ser el mismo bloque, sin alternar el NDI
      if (b.tb != perdido_ || dl_.ndi != perdido_ndi_) error("el reenvío no es el mismo bloque con el mismo NDI");
      perdido_.clear();
    }
    enviar_ack(b.fin, true);
    if (dl_.ndi == dl_ndi_ && dl_ok_) { escribir("bloque repetido"); return; }
    dl_ndi_ = dl_.ndi;
    dl_ok_ = true;
    const pdu_mac m = leer_mac(b.tb);
    if (!m.ok) { error("PDU MAC de bajada mal formada"); return; }
    for (const auto &s : m.sdu) {
      if (s.lcid != 1 && s.lcid != 3) { escribir("SDU de LCID %d sin atender", s.lcid); continue; }
      if (con_canal_) rlc_con_canal(s.datos);
      else rlc(s.datos);
      if (con_canal_ && fase_ != fase::conectado) return;           // ese era el último
    }
    if (o_.reposo == 2 && !hay_nas3_ && !parcial_.empty()) {   // llegan datos que mandar con un mensaje de bajada a medias
      hay_nas3_ = true;
      cola_.push_back({subida_nas(nas3()), 2});
      sr_vence_ = abs_ + 8;
      hito("DATOS_EN_BAJADA");
    }
  }

  // ---- RLC AM (TS 36.322) ----
  void rlc(const std::vector<uint8_t> &d) {
    if (d.size() < 2) { error("PDU RLC corta"); return; }
    if (!(d[0] & 0x80)) {   // STATUS
      const int ack = (d[0] & 0x0f) << 6 | d[1] >> 2, e1 = d[1] >> 1 & 1;
      escribir("RLC STATUS: ACK_SN %d%s", ack, e1 ? " con NACK" : "");
      if (e1) error("el eNB pide retransmitir (NACK RLC)");
      if (sondeo_sn_ >= 0 && ack > sondeo_sn_) {
        escribir("estado de la SN %d a %ld subtramas de concederla", sondeo_sn_, abs_ - sondeo_desde_);
        sondeo_sn_ = -1;
      }
      if (msg5_sn_ >= 0 && ack > msg5_sn_) hito("RLC_ACK_MSG5");
      if (nas2_sn_ >= 0 && ack > nas2_sn_) {
        hito("RLC_ACK_NAS");
        ack_nas2_ = true;
      }
      if (nas3_sn_ >= 0 && ack > nas3_sn_) {
        hito("RLC_ACK_TRAS_REPOSO");
        ack_nas3_ = true;
      }
      if (ack_nas2_ && !o_.reposo) {
        if (!o_.espera_release) terminar();
      } else if (ack_nas2_ && ack_nas3_) {
        terminar();
      } else if (ack_nas2_ && o_.reposo == 1 && reposo_desde_ < 0) {
        reposo_desde_ = abs_;
        plazo_ = abs_ + 60000;   // los 200 turnos del eNB duran unos 33 s
        escribir("sin más datos: a la espera de que el eNB deje de dar turnos");
      }
      return;
    }
    if (d[0] & 0x40) { error("resegmentación RLC no soportada"); return; }
    const bool poll = d[0] & 0x20;
    const int fi = d[0] >> 3 & 3, e = d[0] >> 2 & 1, sn = (d[0] & 3) << 8 | d[1];
    std::vector<size_t> largos;
    size_t i = 2;
    if (e) {   // indicadores de longitud: E (1) y LI (11), de 12 en 12 bits
      size_t bit = 16;
      for (bool mas = true; mas;) {
        if (bit + 12 > 8 * d.size()) { error("cabecera RLC mal formada"); return; }
        uint32_t v = 0;
        for (int k = 0; k < 12; k++, bit++) v = v << 1 | (d[bit / 8] >> (7 - bit % 8) & 1);
        mas = v & 0x800;
        largos.push_back(v & 0x7ff);
      }
      i = (bit + 7) / 8;
    }
    escribir("RLC datos SN %d, FI %d%s", sn, fi, poll ? ", pide estado" : "");
    if (poll) debe_estado_ = true;
    if (sn != rx_sn_) { escribir("SN repetida o fuera de orden (esperaba %d)", rx_sn_); return; }
    rx_sn_ = (rx_sn_ + 1) % 1024;
    std::vector<std::vector<uint8_t>> trozos;
    for (size_t l : largos) {
      if (i + l > d.size()) { error("longitud RLC mayor que la PDU"); return; }
      trozos.emplace_back(d.begin() + long(i), d.begin() + long(i + l));
      i += l;
    }
    trozos.emplace_back(d.begin() + long(i), d.end());
    for (size_t k = 0; k < trozos.size(); k++) {
      const bool empieza = k > 0 || !(fi & 2), acaba = k + 1 < trozos.size() || !(fi & 1);
      if (empieza) parcial_.clear();
      parcial_.insert(parcial_.end(), trozos[k].begin(), trozos[k].end());
      if (acaba) {
        rrc_bajada(parcial_);
        parcial_.clear();
      }
    }
  }

  // ---- RRC (TS 36.331, UPER) ----
  struct escritor {
    std::vector<uint8_t> v;
    int n = 0;
    void bits(uint32_t x, int ancho) {
      for (int i = ancho - 1; i >= 0; i--, n++) {
        if (n % 8 == 0) v.push_back(0);
        v.back() |= uint8_t((x >> i & 1) << (7 - n % 8));
      }
    }
    void octetos(const std::vector<uint8_t> &d) {   // determinante de longitud: 8 bits hasta 127, luego 10 + 14
      if (d.size() < 128) bits(uint32_t(d.size()), 8);
      else bits(0x8000u | uint32_t(d.size()), 16);
      for (uint8_t c : d) bits(c, 8);
    }
  };
  struct lector {
    const std::vector<uint8_t> &v;
    size_t n = 0;
    uint32_t bits(int ancho) {
      uint32_t x = 0;
      for (int i = 0; i < ancho; i++, n++) x = x << 1 | (n / 8 < v.size() ? v[n / 8] >> (7 - n % 8) & 1 : 0);
      return x;
    }
  };

  static constexpr uint8_t MMEC = 0x5a;
  static constexpr uint32_t M_TMSI = 0xc1234560;

  // Mensajes UL-DCCH-NB bien codificados (salvo el 7) que el eNB no ha pedido o que no tocan en ese momento
  static std::vector<uint8_t> rrc_malo(int caso) {
    escritor w;
    switch (caso) {
      case 1: case 2:                                // RRCConnectionReconfigurationComplete-NB, con identificador 0 y 3
        w.bits(0, 5); w.bits(caso == 1 ? 0 : 3, 2); w.bits(0, 3); break;
      case 3: w.bits(3, 5); w.bits(0, 4); break;     // SecurityModeComplete
      case 4: return msg5({0x07, 0x41, 0xba, 0xad}, 0);   // un segundo RRCConnectionSetupComplete-NB
      case 5: w.bits(1, 1); break;                   // messageClassExtension
      case 6: w.bits(15, 5); break;                  // spare1
      case 7: w.bits(6, 5); w.bits(0, 3); w.bits(100, 8); w.bits(7, 8); break;   // NAS de 100 bytes que se corta en el primero
      default: return subida_nas({0x07, 0x56, 0xba, 0xad});   // 8: NAS de subida
    }
    return w.v;
  }

  static std::vector<uint8_t> msg5(const std::vector<uint8_t> &nas, int gummei) {   // RRCConnectionSetupComplete-NB
    escritor w;
    w.bits(0, 1);   // UL-DCCH c1
    w.bits(2, 4);   // rrcConnectionSetupComplete-r13
    w.bits(0, 2);   // rrc-TransactionIdentifier
    w.bits(0, 1);   // criticalExtensions r13
    w.bits(gummei ? 16 : 0, 6);   // opcionales: solo registeredMME-r13, si se pide
    w.bits(0, 3);   // selectedPLMN-Identity 1
    if (gummei) {
      w.bits(gummei == 1, 1);
      if (gummei == 1) {   // PLMN 999/70: con MCC, y MNC de dos cifras
        w.bits(1, 1);
        for (int d : {9, 9, 9}) w.bits(uint32_t(d), 4);
        w.bits(0, 1);
        for (int d : {7, 0}) w.bits(uint32_t(d), 4);
      }
      w.bits(0x8001, 16);   // mmegi
      w.bits(MMEC, 8);
    }
    w.octetos(nas);
    return w.v;
  }
  static std::vector<uint8_t> subida_nas(const std::vector<uint8_t> &nas) {   // ULInformationTransfer-NB
    escritor w;
    w.bits(0, 1);
    w.bits(6, 4);
    w.bits(0, 1);
    w.bits(0, 2);
    w.octetos(nas);
    return w.v;
  }
  // Peticiones NAS de prueba (su contenido no lo mira el eNB; el MME comprueba que llegan intactas)
  static std::vector<uint8_t> nas1(int largo, bool esm) {   // con largo, se alarga para obligar a partir el Msg5 en bloques
    std::vector<uint8_t> v = {0x07, 0x41, 0x71, 0x08, 0x09, 0x99, 0x07, 0x00, 0x00, 0x00, 0x00, 0x10, 0x02, 0xe0, 0xe0,
                              0x00, 0x05, 0x02, 0x01, 0xd0, 0x11};
    if (esm) v.push_back(0xd1);   // ESM information transfer flag (TS 24.301 9.9.4.5)
    for (int i = int(v.size()); i < largo; i++) v.push_back(uint8_t(i * 7 + 1));
    return v;
  }
  static std::vector<uint8_t> nas2() { return {0x07, 0x56, 0x08, 0x09, 0x99, 0x07, 0x00, 0x00, 0x00, 0x00, 0x10}; }
  static std::vector<uint8_t> nas3() { return {0x07, 0x4e, 0x02, 0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77}; }

  void rrc_bajada(const std::vector<uint8_t> &m) {
    escribir("RRC de bajada: %s", hex(m).c_str());
    lector l{m};
    if (l.bits(1)) { error("mensaje RRC de extensión"); return; }
    const uint32_t tipo = l.bits(3);
    if (tipo == 2) {
      escribir("RRCConnectionRelease-NB");
      hito("RELEASE");
      liberado_ = abs_;   // como un módem, aún manda el estado RLC que debe si le dan turno (TS 36.331 5.3.8.3)
      am_.vaciar();
      cola_.clear();      // y lo que tuviera por enviar se pierde con la conexión
      return;
    }
    if (tipo != 0) { escribir("RRC DL-DCCH de tipo %u sin atender", tipo); return; }
    l.bits(2);                               // rrc-TransactionIdentifier
    if (l.bits(1) || l.bits(1)) { error("DLInformationTransfer no soportado"); return; }
    l.bits(2);                               // opcionales
    uint32_t n = l.bits(8);
    if (n & 0x80) n = (n & 0x3f) << 8 | l.bits(8);
    std::vector<uint8_t> nas;
    for (uint32_t i = 0; i < n; i++) nas.push_back(uint8_t(l.bits(8)));
    escribir("NAS de bajada: %s", hex(nas).c_str());
    hito("NAS_BAJADA");
    if (nas_) {
      const bool antes = nas_->registrado();
      for (const auto &r : nas_->recibir(nas)) {
        escribir("NAS de subida: %s", hex(r).c_str());
        am_.enviar(subida_nas(r), !antes && nas_->registrado() ? 1 : 2);
      }
      if (!antes && nas_->registrado()) {
        const uint32_t ip = nas_->ip();
        escribir("REGISTRADO %s ip %u.%u.%u.%u s-tmsi %02x%08x", o_.imsi.c_str(), ip >> 24, ip >> 16 & 255, ip >> 8 & 255, ip & 255,
                 nas_->mmec(), nas_->m_tmsi());
        hito("REGISTRADO");
      }
      return;
    }
    if (con_canal_) {
      if (std::exchange(nas2_puesto_, true)) return;
      escribir("NAS de subida: %s", hex(nas2()).c_str());
      hito("NAS_SUBIDA");
      am_.enviar(subida_nas(nas2()), 1);
      return;
    }
    if (nas2_sn_ < 0) cola_.push_back({subida_nas(nas2()), 1});
  }

  // ---- MAC de subida ----
  struct pendiente {
    std::vector<uint8_t> datos;
    int tipo = 0;        // 0 Msg5, 1 respuesta NAS, 2 datos tras el reposo, 3 mensaje que no toca
    size_t enviado = 0;
  };

  static int indice_bsr(size_t bytes) {   // TS 36.321 tabla 6.1.3.1-1
    static constexpr int T[63] = {0,     10,    12,    14,    17,    19,    22,    26,    31,    36,    42,    49,    57,
                                  67,    78,    91,    105,   125,   146,   171,   200,   234,   274,   321,   376,   440,
                                  515,   603,   706,   826,   967,   1132,  1326,  1552,  1817,  2127,  2490,  2915,  3413,
                                  3995,  4677,  5476,  6411,  7505,  8787,  10287, 12043, 14099, 16507, 19325, 22624, 26487,
                                  31009, 36304, 42502, 49759, 58255, 68201, 79846, 93479, 109439, 128125, 150000};
    for (int i = 0; i < 63; i++)
      if (bytes <= size_t(T[i])) return i;
    return 63;
  }

  // Compone un bloque MAC de exactamente n bytes con las SDU dadas y, si bsr >= 0, un informe corto de búfer
  static std::vector<uint8_t> componer_mac(size_t n, const std::vector<sdu_mac> &sdu, int bsr) {
    auto campo = [](size_t l) { return l < 128 ? 1u : 2u; };
    size_t base = bsr >= 0 ? 2 : 0;
    for (size_t i = 0; i < sdu.size(); i++)
      base += 1 + sdu[i].datos.size() + (i + 1 < sdu.size() ? campo(sdu[i].datos.size()) : 0);
    if (base > n) return {};
    size_t sobra = n - base;
    const bool al_final = sobra > 2 || (sdu.empty() && bsr < 0);
    std::vector<uint8_t> cab, carga;
    if (!al_final)
      for (size_t i = 0; i < sobra; i++) cab.push_back(0x20 | 31);   // relleno de 1 o 2 bytes, delante
    if (bsr >= 0) {
      cab.push_back(uint8_t((!sdu.empty() || al_final ? 0x20 : 0) | 29));
      carga.push_back(uint8_t(bsr));   // grupo de canales 0
    }
    for (size_t i = 0; i < sdu.size(); i++) {
      const bool ultimo = i + 1 == sdu.size() && !al_final;
      cab.push_back(uint8_t((ultimo ? 0 : 0x20) | sdu[i].lcid));
      if (!ultimo) {
        const size_t l = sdu[i].datos.size();
        if (l < 128) cab.push_back(uint8_t(l));
        else cab.push_back(uint8_t(0x80 | l >> 8)), cab.push_back(uint8_t(l));
      }
      carga.insert(carga.end(), sdu[i].datos.begin(), sdu[i].datos.end());
    }
    if (al_final) cab.push_back(31);
    cab.insert(cab.end(), carga.begin(), carga.end());
    cab.resize(n, 0);
    return cab;
  }

  // Las PDU de "rlcmalo": lo que un módem defectuoso u hostil puede escribir en SRB1bis. El eNB tiene que descartarlas sin
  // pararse ni mover ninguna ventana, y el intercambio NAS tiene que terminar después en la misma conexión.
  std::vector<uint8_t> rlc_mala(int caso) const {
    escritor w;
    if (caso <= 3) {   // STATUS: D/C, CPT, ACK_SN, E1 y, por cada NACK, SN, E1, E2 y SOstart y SOend
      w.bits(0, 1);
      w.bits(caso == 1 ? 1 : 0, 3);                  // 1: CPT reservado
      w.bits(uint32_t(rx_sn_), 10);
      w.bits(caso == 1 ? 0 : 1, 1);
      if (caso == 2) {                               // 2: NACK de una SN que el eNB no ha enviado
        w.bits(uint32_t((rx_sn_ + 5) % 1024), 10);
        w.bits(0, 2);
      } else if (caso == 3) {                        // 3: tramo que acaba antes de empezar, de una PDU sin confirmar
        w.bits(uint32_t((rx_sn_ + 1023) % 1024), 10);
        w.bits(1, 2);
        w.bits(10, 15);
        w.bits(5, 15);
      }
      return w.v;
    }
    // Datos con la SN que el eNB espera (VR(R)). 4: un LI de 2000 en una PDU de 8 bytes; 5: un LI 0; 6: un tramo de 3
    // bytes, sin sitio para su cabecera (una PDU de 1 byte ni llega a RLC: la descarta el MAC)
    w.bits(1, 1);
    w.bits(caso == 6, 1);                            // RF
    w.bits(0, 3);                                    // P, FI
    w.bits(caso == 6 ? 0 : 1, 1);                    // E
    w.bits(uint32_t(tx_sn_), 10);
    if (caso == 6) {
      w.bits(0, 8);                                  // LSF y media SO
      return w.v;
    }
    w.bits(0, 1);
    w.bits(caso == 4 ? 2000 : 0, 11);
    w.bits(0, 4);
    for (char c : {'m', 'a', 'l', 'a'}) w.bits(uint8_t(c), 8);
    return w.v;
  }

  // Lo que va en la siguiente concesión: estado RLC si se debe y datos de la cola (segmentados si no caben)
  std::vector<uint8_t> construir_tb(int n) {
    if (con_canal_) return tb_con_canal(size_t(n));
    if (o_.fallo == "rlcmalo" && debe_estado_ && malo_ < 6) {   // antes del primer estado: hay una PDU suya sin confirmar
      const int caso = o_.rlc_malo ? o_.rlc_malo : malo_ + 1;
      size_t queda = 0;
      for (const auto &p : cola_) queda += p.datos.size() - p.enviado + 2;
      const std::vector<uint8_t> pdu = rlc_mala(caso);
      const std::vector<uint8_t> t = componer_mac(size_t(n), {{3, pdu}}, indice_bsr(queda));
      if (!t.empty()) {
        malo_ = o_.rlc_malo ? 6 : malo_ + 1;
        escribir("rlcmalo %d: %s", caso, hex(pdu).c_str());
        return t;
      }
    }
    std::vector<sdu_mac> sdu;
    size_t ocupado = 2;   // informe de búfer
    if (debe_estado_) {
      sdu.push_back({3, {uint8_t(rx_sn_ >> 6 & 0x0f), uint8_t(rx_sn_ << 2)}});
      debe_estado_ = false;
      ocupado += 3 + 2;
    }
    if (!cola_.empty()) {
      pendiente &p = cola_.front();
      const size_t queda = p.datos.size() - p.enviado, sitio = size_t(n) > ocupado + 3 + 2 ? size_t(n) - ocupado - 3 - 2 : 0;
      const size_t trozo = std::min(queda, sitio);
      if (trozo) {
        const bool primero = p.enviado == 0, ultimo = trozo == queda;
        if (ultimo) sondeo_sn_ = tx_sn_, sondeo_desde_ = abs_;   // lleva el bit de sondeo
        const int fi = (primero ? 0 : 2) | (ultimo ? 0 : 1);
        std::vector<uint8_t> pdu = {uint8_t(0x80 | (ultimo ? 0x20 : 0) | fi << 3 | tx_sn_ >> 8), uint8_t(tx_sn_)};
        pdu.insert(pdu.end(), p.datos.begin() + long(p.enviado), p.datos.begin() + long(p.enviado + trozo));
        sdu.push_back({3, pdu});
        p.enviado += trozo;
        static const char *const NOMBRE[] = {"Msg5", "respuesta NAS", "datos tras el reposo",
                                              "mensaje RRC que no toca"};
        escribir("RLC envía SN %d (%zu de %zu bytes de %s)", tx_sn_, trozo, p.datos.size(), NOMBRE[p.tipo]);
        if (ultimo) {
          if (p.tipo == 0) {
            msg5_sn_ = tx_sn_;
            escribir("NAS de subida (Msg5): %s", hex(nas1(o_.largo_nas, o_.esm)).c_str());
            hito("MSG5");
          } else if (p.tipo == 1) {
            nas2_sn_ = tx_sn_;
            escribir("NAS de subida: %s", hex(nas2()).c_str());
            hito("NAS_SUBIDA");
          } else if (p.tipo == 3) {
            escribir("RRC que no toca: %s", hex(p.datos).c_str());
          } else {
            nas3_sn_ = tx_sn_;
            escribir("NAS de subida: %s", hex(nas3()).c_str());
            hito("NAS_TRAS_REPOSO");
          }
          cola_.pop_front();
        }
        tx_sn_ = (tx_sn_ + 1) % 1024;
      }
    }
    size_t queda = 0;
    for (const auto &p : cola_) queda += p.datos.size() - p.enviado + 2;
    std::vector<uint8_t> t = componer_mac(size_t(n), sdu, indice_bsr(queda));
    if (t.empty()) t = componer_mac(size_t(n), sdu, -1);   // sin informe si no cabe
    if (t.empty()) error("el bloque concedido no admite ni lo imprescindible");
    if (liberado_ >= 0) liberado_contestado_ = true;
    return t;
  }

  void plazos(long abs) {
    if (liberado_ >= 0 && (liberado_contestado_ || abs - liberado_ > 1000)) {
      if (!liberado_contestado_) escribir("sin turno para el estado RLC tras la liberación");
      terminar();
      return;
    }
    if (fase_ == fase::rar && abs > fin_preambulo_ + 1500) {
      if (intentos_++ < 2) {
        error("sin RAR: se repite el preámbulo");
        o_.desde = abs + 8;
        fase_ = fase::inicio;
      } else {
        error("sin RAR");
        terminar();
      }
    }
    if (fase_ == fase::conectado && o_.reposo == 1 && reposo_desde_ >= 0 && !hay_nas3_ && abs - ultimo_turno_ > 4000) {
      hay_nas3_ = true;   // el eNB ya no da turnos: llegan datos nuevos
      cola_.push_back({subida_nas(nas3()), 2});
      sr_vence_ = abs + SR_PROHIBIDO;
      hito("DATOS_EN_REPOSO");
    }
    if (fase_ == fase::conectado && sr_vence_ >= 0 && abs >= sr_vence_) {   // sin turno: acceso aleatorio (36.321 5.4.4)
      sr_vence_ = -1;
      ra_conectado_ = true;
      intentos_ = 0;
      o_.preambulo = (o_.preambulo + 5) % 12;
      o_.desde = abs + 8;
      rx_.cancelar();
      fase_ = fase::inicio;
    }
    if (fase_ == fase::contencion && abs > plazo_cr_) {
      error("sin resolución de la contención");
      if (++intentos_cr_ < 3) {
        o_.desde = abs + 8;
        rx_.cancelar();
        fase_ = fase::inicio;
      } else terminar();
    }
    if (fase_ == fase::conectado && sondeo_sn_ >= 0 && abs - sondeo_desde_ > 2000) {   // 8 sondeos de 250 ms
      error("sin estado RLC en 2 s: el módem llegaría al máximo de retransmisiones");
      sondeo_sn_ = -1;
    }
    if ((fase_ == fase::msg4 || fase_ == fase::conectado) && abs > plazo_) {
      error(fase_ == fase::msg4 ? "sin Msg4 (contención)" : "se acabó el plazo conectado");
      terminar();
    }
  }

  opciones_ue o_;
  FILE *log_;
  celda_dl celda_;
  receptor_bajada rx_;
  demodulador demod_;
  int spt_;
  std::vector<tramo> tramos_;
  std::vector<std::string> hitos_;
  int acceso_ = 1;
  fase fase_ = fase::inicio;
  long abs_ = 0, fin_en_ = 0, fin_preambulo_ = 0, plazo_ = 0;
  bool apagado_ = false, sincronizado_ = false, nack_dado_ = false, debe_estado_ = false;
  int errores_ = 0, intentos_ = 0;
  uint16_t ra_rnti_ = 0, tc_rnti_ = 0;
  dl_pendiente dl_;
  int dl_ndi_ = -1, ul_ndi_ = 0, tx_sn_ = 0, rx_sn_ = 0, msg5_sn_ = -1, nas2_sn_ = -1;
  bool dl_ok_ = false;              // el último bloque de bajada recibido se descodificó
  int malo_ = 0;                    // PDU mal formadas ya enviadas (fallo rlcmalo)
  std::vector<uint8_t> perdido_;    // bloque de bajada que el UE ha rechazado o no ha oído (fallos nackdl y sordodl)
  int perdido_ndi_ = 0;
  int sondeo_sn_ = -1;              // última SN enviada con bit de sondeo y sin estado todavía
  long sondeo_desde_ = 0;
  long liberado_ = -1;               // subtrama en que llegó el RRCConnectionRelease-NB
  bool liberado_contestado_ = false;
  uint16_t crnti_ = 0;
  bool ra_conectado_ = false, hay_nas3_ = false, ack_nas2_ = false, ack_nas3_ = false;
  long reposo_desde_ = -1, sr_vence_ = -1, ultimo_turno_ = 0, plazo_cr_ = 0;
  int nas3_sn_ = -1, intentos_cr_ = 0;
  long corte_hasta_ = 0;
  int cortado_ = 0;                 // el último acceso en que hubo corte
  std::vector<std::pair<long, long>> subidas_;   // primera y última subtrama de cada NPUSCH
  std::vector<uint8_t> ul_tb_, parcial_;
  std::deque<pendiente> cola_;
  // Con canal
  bool con_canal_;
  receptor_con_ruido ruidoso_;
  desvanecimiento ganancia_ul_;
  std::mt19937_64 azar_;
  rlc_am am_;
  bool nas2_puesto_ = false, msg4_perdido_ = false;
  long mira_desde_ = 0;                          // antes no se busca ninguna DCI
  long ultima_dci_ = 0;                          // para él
  // Con NAS de verdad
  std::unique_ptr<nas_ue> nas_;
  bool cerca_ = false;                           // con la señal de snr_registro
  bool por_aviso_ = false, por_su_cuenta_ = false, vuelve_ = false;   // esta conexión: porque le llaman, porque quiere, y viniendo de reposo
  int ciclo_ = 0, rmax_aviso_ = 0, turno_aviso_ = 0;   // del SIB2: ciclo en tramas (0: sin leer) y subtrama en que escucha
  struct { long inicio = -1, msg4 = -1, nas = -1; int preambulos = 0, ra = 0, bajada = 0, subida = 0; } n_;   // de este acceso
};

}  // namespace nb::sim
