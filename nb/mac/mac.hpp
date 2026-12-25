// nextGeNBIot: el planificador. Acceso aleatorio, datos de cada módem, difusión y avisos a los que duermen. Sin OAI ni estado
// global: lo que necesita del RRC entra por nb_mac_entorno_t y lo que decide sale, subtrama a subtrama, en nb_mac_orden_t.
#pragma once
#include <array>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <list>
#include <memory>
#include <string>
#include "../rlc/rlc.hpp"
#include "cabecera.hpp"
#include "recursos.hpp"
#include "subida.hpp"

namespace nb::mac {

// NPDSCH: TS 36.213 tabla 16.4.1.5.1-1, los MCS que se usan
inline constexpr int TBS_DL[14][8] = {
    {16, 32, 56, 88, 120, 152, 208, 256},       {24, 56, 88, 144, 176, 208, 256, 344},      {32, 72, 144, 176, 208, 256, 328, 424},
    {40, 104, 176, 208, 256, 328, 440, 568},    {56, 120, 208, 256, 328, 408, 552, 680},    {72, 144, 224, 328, 424, 504, 680, 872},
    {88, 176, 256, 392, 504, 600, 808, 1032},   {104, 224, 328, 472, 584, 680, 968, 1224},  {120, 256, 392, 536, 680, 808, 1096, 1352},
    {136, 296, 456, 616, 776, 936, 1256, 1544}, {144, 328, 504, 680, 872, 1032, 1384, 1736}, {176, 376, 584, 776, 1000, 1192, 1608, 2024},
    {208, 440, 680, 904, 1128, 1352, 1800, 2280}, {224, 488, 744, 1128, 1256, 1544, 2024, 2536}};
inline constexpr int N_SF[8] = {1, 2, 3, 4, 5, 6, 8, 10};
inline constexpr int REP_DL[3] = {1, 2, 4};                          // repeticiones del NPDSCH del acceso por nivel de cobertura
inline constexpr int MCS_RAR[3] = {4, 10, 4}, MCS_MSG4 = 5, MCS_DATOS = 4;
inline constexpr int RETARDO_DATOS = 5;                              // del final del NPDCCH al NPDSCH, más k0
inline constexpr int RETARDO_ACK[4] = {13, 15, 17, 18};              // TS 36.213 tabla 16.4.2-2
inline constexpr int RETARDO_MSG3[4] = {12, 16, 32, 64}, RETARDO_SUBIDA[4] = {8, 16, 32, 64};
inline constexpr int N_RU_MSG3[8] = {4, 3, 1, 1, 1, 1, 1, 1};
inline constexpr int SONDEO = 40, SONDEO_CALLADO = 60000, SONDEO_AUSENTE = 5000;   // cada cuánto se pregunta: recién usado, sin nada que decir, sin contestar
inline constexpr int PERDIDO = 30000;                                // sin oír nada tras 12 turnos perdidos: se da por ido
inline constexpr int SIN_CONFIRMAR = 2000;                           // enviada la orden de liberar, se cierra aunque no conteste
inline constexpr int DUDA = 15000, TURNOS_DUDA = 4;                  // sin ACK del Msg4: cuánto se le guarda el sitio y cuántos turnos se le dan
inline constexpr nb_mac_concesion_t TURNO_DUDA{2, 7, 10, 344};       // 80 ms con pocos bits: cabe el Msg5 y llega con poca señal
inline constexpr int CALLADO = 512;                                  // antes de esto, un módem no pide turno con un preámbulo
inline constexpr int ESPERA_RX = 3;                                  // la capa física escucha con tres subtramas de adelanto
inline constexpr int DV[16] = {0, 10, 14, 19, 26, 36, 49, 67, 84, 125, 171, 234, 321, 768, 1500, 1500};   // TS 36.321 tabla 6.1.3.10-1
inline constexpr int BSR[64] = {0, 10, 12, 14, 17, 19, 22, 26, 31, 36, 42, 49, 57, 67, 78, 91, 105, 125, 146, 171, 200, 234,
    274, 321, 376, 440, 515, 603, 706, 826, 967, 1132, 1326, 1552, 1817, 2127, 2490, 2915, 3413, 3995, 4677, 5476, 6411, 7505,
    8787, 10287, 12043, 14099, 16507, 19325, 22624, 26487, 31009, 36304, 42502, 49759, 58255, 68201, 79846, 93479, 109439,
    128125, 150000, 300000};
inline constexpr int RNTI0 = 0x0101, MAX_RNTI = 64;                  // los RA-RNTI llegan a 0x0100
inline constexpr int P_RNTI = 0xFFFE;
inline constexpr int REP_AVISO = 4;                                  // repeticiones del aviso por cada una de su DCI: que no sea él lo que se pierda
inline constexpr int POR_AVISO = 15, MAX_AVISOS = 64;                // módems en un Paging-NB (el decimosexto no cabe en 680 bits) y a la espera

// Retardo k0 del NPDSCH (TS 36.213 tabla 16.4.1-1)
inline int k0_datos(int i, int rmax) { return !i ? 0 : rmax >= 128 ? 16 << (i - 1) : i <= 4 ? 4 * i : 1 << i; }
// Repeticiones del NPDCCH dentro de Rmax (tablas 16.6-1 y 16.6-2)
inline int campo_rep_dci(int r, int rmax) {
  int campo = 0;
  for (int x = rmax >= 8 ? rmax / 8 : 1; x < r; x *= 2) campo++;
  return campo;
}
inline int campo_rep_datos(int r) { int i = 0; while (1 << i < r) i++; return i; }

class Mac {
 public:
  Mac(const nb_mac_config_t &c, const nb_mac_entorno_t &e)
      : c_(c), e_(e), rlc_{c.rlc.sondeo, c.rlc.cada_pdus, c.rlc.cada_bytes, c.rlc.reenvios}, dl_(c_), ul_(c_) {
    for (int i = 0; i < MAX_RNTI; i++) libres_.emplace_back(0, 0, rlc_);
  }
  Mac(const Mac &) = delete;

  void abrir(Sf t) {
    ahora_ = t;
    if (empezado_) return;
    empezado_ = true;
    dl_.horizonte(t / c_.si_ventana * c_.si_ventana);
    ampliar(t + 1 + 160);
  }

  // Lo recibido ----------------------------------------------------------------------------------------------------
  void preambulo(int indice, int ce, int sfn, int avance) {
    if (accesos_.size() == 50) accesos_.erase(std::ranges::min_element(accesos_, {}, &Acceso::orden));
    accesos_.push_back({.orden = ++n_accesos_, .preambulo = indice, .ce = std::clamp(ce, 0, 2), .avance = avance,
                        .ra_rnti = std::uint16_t((sfn >> 2) + 1), .hasta = ahora_ + c_.rar_ventana});
  }
  // Tras un preámbulo, a los módems callados no se les pregunta nada hasta que llegue algo o pase un rato: puede ser suyo
  void acceso_en_curso() { pausa_ = ahora_ + 596; }

  void ack(std::uint16_t rnti, bool si) {
    Ue *u = buscar(rnti);
    if (!u) return di("HARQ de un RNTI desconocido (%x): se ignora", rnti);
    if (u->hace == ESPERA_ACK) {
      u->hace = NADA;
      if (si) {
        u->intentos = 0;
        u->sordo = false;
        u->oido = ahora_;
        u->avisado = false;
        u->ul_ultima.reset();
        if (u->pide_acuse) u->debe_acuse = true;
        u->rlc.bloque(true, ahora_);
        if (u->liberacion == ENVIADA) {
          u->liberacion = u->rlc.datos() || u->rlc.debe_estado() ? EN_COLA : ENTREGADA;
          u->liberacion_desde = ahora_;
        }
      } else {
        di("Datos de bajada: NACK, intento %d", u->intentos + 1);
        if (++u->intentos <= 6) u->repite = u->hay_datos = true;
        else {
          u->intentos = 0;
          u->sordo = true;
          u->rlc.bloque(false, ahora_);
        }
      }
      return;
    }
    const auto a = std::ranges::find_if(accesos_, [=](const Acceso &x) { return x.fase >= MSG4 && x.rnti == rnti; });
    di("MSG4 %sACK: UE %x %s", si ? "" : "N", rnti, si ? "conectado" : "se retransmite");
    if (a == accesos_.end()) return;
    if (!si) {
      if (a->envios <= 4) a->fase = MSG4;
      else if (c_.turno_sin_ack) accesos_.erase(a);                  // ya no se le manda más
      if (c_.turno_sin_ack && !u->duda) {
        u->duda = u->oido = ahora_;
        u->por_subir = std::max(u->por_subir, 1);
      }
      return;
    }
    accesos_.erase(a);
    u->duda.reset();
    u->conectado = true;
    u->oido = u->activo = ahora_;
    u->hace = u->escuchando ? NADA : u->por_subir > 0 ? SUBIR : BAJAR;
  }

  void bloque(std::uint16_t rnti, std::span<const std::uint8_t> b) {
    pausa_ = 0;
    recibir(rnti, b);
    if (Ue *u = buscar(rnti); u && u->liberacion == ENTREGADA) soltar(*u, "confirmada por el modem");
  }

  // Del RRC ---------------------------------------------------------------------------------------------------------
  void enviar(std::uint16_t rnti, std::uint32_t conexion, std::span<const std::uint8_t> sdu) {
    Ue *u = buscar(rnti);
    if (!u || u->conexion != conexion) return di("mensaje para una conexion que ya no esta (%x)", rnti);
    if (!u->rlc.enviar(sdu)) return di("RNTI %x: tiene demasiado por recibir, se tira un mensaje de %zu bytes", rnti, sdu.size());
    u->hay_datos = true;
  }
  void liberar(std::uint16_t rnti, std::uint32_t conexion) {
    if (Ue *u = buscar(rnti); u && u->conexion == conexion) u->liberacion = PEDIDA;
  }
  // El MME llama a un módem dormido. Lo repite mientras no contesta: si el aviso anterior no ha salido, con ese basta
  void avisar(const nb_mac_aviso_t &a) {
    if (std::ranges::any_of(avisos_, [&](const Aviso &x) { return x.quien.mmec == a.mmec && x.quien.m_tmsi == a.m_tmsi; })) return;
    if (avisos_.size() == MAX_AVISOS) return di("hay %d avisos a la espera: se descarta uno", MAX_AVISOS);
    const Sf ciclo = 10 * c_.aviso_ciclo, suya = 10 * (a.indice % c_.aviso_ciclo) + 9;   // TS 36.304 7, con nB = T
    avisos_.push_back({a, suya + (ahora_ + 1 - suya + ciclo - 1) / ciclo * ciclo});
  }

  // Al final de la subtrama: qué se hace con cada módem y qué sale ------------------------------------------------
  const nb_mac_orden_t &cerrar() {
    for (Ue &u : ues_) decidir(u);
    accesos_.remove_if([&](const Acceso &a) { return ahora_ > a.hasta + (a.fase == ACK_MSG4 ? 64 : 0); });
    quitar([&](const Ue &u) { return !u.conectado && !u.duda && !en_acceso(u.rnti); });
    dl_.olvidar(ahora_);
    ul_.olvidar(ahora_);
    colocar_avisos();
    const Sf k0 = ahora_ + 1;
    const int t_uss = c_.uss_rmax * c_.uss_g;
    const bool uss = k0 % t_uss == t_uss / 4;
    if (toca_comun()) {
      ampliar(k0 + 256);
      for (Acceso &a : accesos_) if (a.fase == MSG4) resolver(a, k0);   // antes que los RAR: están más cerca de entrar
      // Los de una misma ocasión van en un solo RAR: comparten RA-RNTI, y quien recibe una DCI deja de mirar las demás
      std::vector<std::vector<Acceso *>> ocasiones;
      for (Acceso &a : accesos_) {
        if (a.fase != RAR) continue;
        const auto o = std::ranges::find_if(ocasiones, [&](const auto &g) { return g[0]->ra_rnti == a.ra_rnti && g[0]->ce == a.ce; });
        if (o == ocasiones.end()) ocasiones.push_back({&a});
        else o->push_back(&a);
      }
      for (auto &o : ocasiones) responder(o, k0);
      for (Ue &u : ues_) if (u.contencion) turno_comun(u, k0);
    }
    if (uss) {
      ampliar(k0 + t_uss);
      // Todos comparten espacio de búsqueda: por turno, y el que lo consigue pasa al final
      for (auto i = ues_.begin(), fin = ues_.end(); i != fin; ++i) {
        Ue &u = *i;
        if (!u.conectado && !(u.duda && cabe_la_duda(u, k0))) continue;
        bool hecho = false;
        if (u.hace == BAJAR) hecho = bajar(u, k0);
        else if (u.hace == SUBIR && u.por_subir > 0 && (hecho = subir(u, k0, c_.uss_rmax, c_.uss_rmax, u.por_subir))) u.hace = NADA;
        if (hecho) {
          ues_.splice(ues_.end(), ues_, i);
          break;
        }
      }
    }
    return emitir();
  }

  bool toca_comun() const { return (ahora_ + 1) % (c_.css_rmax[0] * c_.css_g) == 0; }
  bool espera_msg3() const { return std::ranges::any_of(accesos_, [](const Acceso &a) { return a.fase == MSG3; }); }
  // SNR de un bloque de datos o de un Msg3, antes de que llegue por bloque()
  void medida(std::uint16_t rnti, double snr, bool recibido) {
    if (Ue *u = buscar(rnti)) {
      if (recibido || !u->duda) u->senal.medida(snr, recibido);      // en duda, puede que ahí no transmitiera nadie
    } else for (Acceso &a : accesos_) if (a.fase == MSG3 && a.rnti == rnti) a.senal.medida(snr, recibido);
  }
  int modems() const { return int(std::ranges::count_if(ues_, &Ue::conectado)); }

 private:
  enum Hace { NADA, SUBIR, BAJAR, ESPERA_ACK };
  enum Liberacion { NO, PEDIDA, EN_COLA, ENVIADA, ENTREGADA };        // la orden al módem
  struct Ue {
    Ue(std::uint16_t r, std::uint32_t c, const rlc::Ajustes &a) : rnti(r), conexion(c), rlc(a) {}
    std::uint16_t rnti;
    std::uint32_t conexion;                                          // para no confundirla con otra anterior del mismo RNTI
    bool conectado = false;
    std::optional<Sf> duda;                                          // no se oyó el ACK de su Msg4, desde cuándo: quizá esté conectado
    Hace hace = NADA;
    int por_subir = 0, phr = 0;                                      // bytes; margen de potencia (0..3)
    // Bajada: el último bloque, por si hay que repetirlo
    std::vector<std::uint8_t> bloque;
    bool repite = false, ndi_dl = false, hay_datos = false;
    bool pide_acuse = false, debe_acuse = false;                     // el bloque pide un estado al RLC del módem; ya le ha llegado
    bool sordo = false;                                              // no ha oído un bloque en siete envíos: no se le manda más hasta que hable
    int intentos = 0;
    // Subida
    bool ndi_ul = false, ndi_dci = false, escuchando = false;        // del último bloque recibido y de la última DCI
    Sf ul_fin = 0;
    std::optional<Sf> ul_ultima;                                     // la última vez que se supo de él o se le preguntó
    int perdidas = 0, sondeos = 0;
    bool avisado = false;                                            // ya se ha dicho que no está
    nb_mac_concesion_t concesion{};
    std::optional<Sf> contencion;                                    // acceso con C-RNTI por resolver, desde cuándo
    std::optional<Sf> estado_desde;                                  // estado RLC suelto por enviar, desde cuándo
    Liberacion liberacion = NO;
    Sf liberacion_desde = 0;
    Sf oido = 0;                                                     // último bloque o ACK recibido
    Sf activo = 0;                                                   // últimos datos, suyos o para él, o que dijo que los tenía
    Sf vacio = 0;                                                    // último turno en que no tenía nada que mandar
    Senal senal;
    bool rota = false;                                               // el RLC se ha rendido, y ya se ha dicho
    rlc::Am rlc;
  };
  enum Fase { RAR, MSG3, MSG4, ACK_MSG4 };
  struct Acceso {
    unsigned orden;
    Fase fase = RAR;
    int preambulo, ce, avance;
    std::uint16_t ra_rnti, rnti = 0;
    std::array<std::uint8_t, 18> msg4{};
    int envios = 0;
    Senal senal;
    Sf hasta = 0;                                                    // cuándo deja de esperar el módem
  };
  struct Aviso { nb_mac_aviso_t quien; Sf ocasion; };                // y desde qué subtrama escucha
  using Pdu = std::vector<std::uint8_t>;
  struct Emision { Sf t; nb_mac_bajada_t que; Pdu pdu; };
  struct Escucha { Sf t; nb_mac_subida_t que; };

  [[gnu::format(printf, 2, 3)]] void di(const char *f, ...) const {
    char s[200];
    va_list a;
    va_start(a, f);
    std::vsnprintf(s, sizeof s, f, a);
    va_end(a);
    e_.registro(s);
  }
  Ue *buscar(std::uint16_t rnti) {
    const auto i = std::ranges::find(ues_, rnti, &Ue::rnti);
    return i == ues_.end() ? nullptr : &*i;
  }
  void quitar(auto &&cual) {
    for (auto i = ues_.begin(); i != ues_.end();)
      if (const auto u = i++; cual(*u)) libres_.splice(libres_.begin(), ues_, u);
  }
  bool en_acceso(std::uint16_t rnti) const {
    return std::ranges::any_of(accesos_, [=](const Acceso &a) { return a.fase != RAR && a.rnti == rnti; });
  }
  // El primero sin usar. Si están todos dados, se queda sin sitio el que más lleva sin contestar, y antes si está en duda;
  // 0 si contestan todos
  std::uint16_t rnti_libre() {
    for (int r = RNTI0; r < RNTI0 + MAX_RNTI; r++)
      if (!buscar(std::uint16_t(r)) && !en_acceso(std::uint16_t(r))) return std::uint16_t(r);
    auto peor = ues_.end();
    for (auto i = ues_.begin(); i != ues_.end(); ++i)
      if ((i->conectado ? i->perdidas > 12 : i->duda && !en_acceso(i->rnti)) &&
          (peor == ues_.end() || std::pair(i->conectado, i->oido) < std::pair(peor->conectado, peor->oido))) peor = i;
    if (peor == ues_.end()) return 0;
    const std::uint16_t r = peor->rnti;
    di("RNTI %x: no contesta y hace falta su sitio", r);
    libres_.splice(libres_.begin(), ues_, peor);
    return r;
  }

  // Un bloque de subida
  void recibir(std::uint16_t rnti, std::span<const std::uint8_t> b) {
    const Bloque partes = leer(b);
    if (!partes.n) di("cabecera MAC de subida incoherente (%zu bytes): se ignora el bloque", b.size());
    // Msg3 de un módem conectado: llega con el RNTI provisional del RAR y dentro dice quién es
    if (partes.lleva(C_RNTI)) {
      const auto a = std::ranges::find_if(accesos_, [=](const Acceso &x) { return x.fase == MSG3 && x.rnti == rnti; });
      for (const auto &[lcid, d] : partes)
        if (lcid == C_RNTI) rnti = std::uint16_t(d[0] << 8 | d[1]);
      Ue *u = buscar(rnti);
      const bool nuestro = u && (u->conectado || u->duda);
      if (nuestro && a != accesos_.end()) u->senal = a->senal;
      if (a != accesos_.end()) accesos_.erase(a);
      if (!nuestro) return di("acceso de un RNTI que no esta conectado (%x)", rnti);
    }
    Ue *u = buscar(rnti);
    const bool msg3 = !u || !u->escuchando || partes.lleva(CCCH) || partes.lleva(C_RNTI);
    di("SUBIDA recibida: %zu bytes, %d partes, %s", b.size(), partes.n, msg3 ? "Msg3" : "datos");
    if (u && u->duda && !partes.lleva(CCCH)) estaba_conectado(*u);
    if (u) {
      if (partes.lleva(CCCH)) u->ndi_dci = false;
      u->ndi_ul = !msg3 && !u->ndi_ul;
      u->escuchando = u->debe_acuse = u->sordo = false;
      u->perdidas = u->por_subir = 0;
      u->avisado = false;
      u->ul_ultima = ahora_ - 1;
      u->oido = ahora_;
    }
    bool algo = partes.lleva(C_RNTI);                                // si vuelve estando conectado, es que tiene datos
    for (const auto &[lcid, d] : partes) {
      if (lcid == C_RNTI && u) otro_acceso(*u);
      else if (lcid == BSR_CORTO && u) u->por_subir = BSR[d[0] & 0x3F];
      else if (lcid == CCCH && d.size() >= 2) { msg3_nuevo(rnti, d); u = buscar(rnti); }
      else if (lcid == SRB1BIS && u) {
        algo = algo || (d.size() > 1 && son_datos(d[0]));
        if (const char *mal = u->rlc.llega(d, [&](rlc::Bytes m) { e_.sube(rnti, m.data(), int(m.size())); }))
          di("RNTI %x: PDU RLC descartada (%s)", rnti, mal);
      } else if (u && lcid > CCCH && lcid < PHR) di("RNTI %x: %zu bytes por el canal %d, que no se usa", rnti, d.size(), lcid);
    }
    if (u) (algo || u->por_subir > 0 ? u->activo : u->vacio) = ahora_;
  }

  static bool son_datos(std::uint8_t rlc) { return rlc & 0x80; }     // y no un estado (TS 36.322 6.2.1)
  static bool pide_acuse(std::uint8_t rlc) { return (rlc & 0xA0) == 0xA0; }

  void msg3_nuevo(std::uint16_t rnti, std::span<const std::uint8_t> d) {
    const std::span ccch = d.subspan(1);                             // el primer byte lleva el margen de potencia y lo que queda por subir
    const auto a = std::ranges::find_if(accesos_, [=](const Acceso &x) { return x.fase == MSG3 && x.rnti == rnti; });
    if (a == accesos_.end()) return di("Msg3 sin acceso en curso (RNTI %x)", rnti);
    const std::uint8_t *msg4 = e_.msg3(rnti, ++conexiones_, ccch.data(), int(ccch.size()));
    if (!msg4) return di("Msg3 que no vale (RNTI %x)", rnti);
    di("Receive MSG3: RNTI %x, preambulo %d, CE %d", rnti, a->preambulo, a->ce);
    accesos_.remove_if([&](const Acceso &x) { return x.fase >= MSG4 && x.rnti == rnti; });

    // Conexión nueva, módem nuevo: su RLC empieza de cero antes de que salga el Msg4 (O47)
    quitar([=](const Ue &x) { return x.rnti == rnti; });
    ues_.splice(ues_.end(), libres_, libres_.begin());
    Ue *u = &ues_.back();
    std::destroy_at(u);
    std::construct_at(u, rnti, conexiones_, rlc_);
    u->ul_ultima = ahora_ - 1;
    u->oido = ahora_;
    u->senal = a->senal;
    u->phr = d[0] >> 4 & 3;
    u->por_subir = DV[d[0] & 15];

    a->msg4 = {0x20 | 28, CCCH};                                     // identidad de resolución de la contención y CCCH
    std::copy_n(ccch.begin(), std::min<std::size_t>(6, ccch.size()), a->msg4.begin() + 2);
    std::copy_n(msg4, 10, a->msg4.begin() + 8);
    a->fase = MSG4;
    a->envios = 0;
    a->hasta = ahora_ + c_.contencion;
    accesos_.splice(accesos_.end(), accesos_, a);
  }

  // Sin ACK del Msg4 no se sabe qué se perdió. Si fue el Msg4, basta con repetirlo. Si fue el ACK, el módem ya está conectado
  // y solo mira en su espacio de búsqueda: ahí se le dan unos turnos y, si no los usa, se le guarda el sitio callado, porque
  // al no tener turno volverá con un preámbulo y su C-RNTI
  void en_duda(Ue &u) {
    if (u.escuchando) {
      if (ahora_ < u.ul_fin + 12) return;
      u.escuchando = false;
      u.perdidas++;
    }
    u.hace = u.perdidas < TURNOS_DUDA ? SUBIR : NADA;
    if (ahora_ - *u.duda <= DUDA) return;
    di("RNTI %x: no se oyo el ACK del Msg4 ni ha vuelto, se olvida", u.rnti);
    u.duda.reset();
    u.hace = NADA;
  }
  // Con el Msg4 en el aire se espera su respuesta. Y dentro del espacio común no: quien siga esperando el Msg4 tomaría la DCI
  // por suya
  bool cabe_la_duda(const Ue &u, Sf k0) const {
    const auto a = std::ranges::find_if(accesos_, [&](const Acceso &x) { return x.fase >= MSG4 && x.rnti == u.rnti; });
    return a == accesos_.end() || (a->fase == MSG4 && k0 % (c_.css_rmax[0] * c_.css_g) >= 2 * c_.css_rmax[0]);
  }
  void estaba_conectado(Ue &u) {
    di("RNTI %x: estaba conectado, se perdio el ACK del Msg4", u.rnti);
    u.duda.reset();
    u.conectado = true;
    u.activo = ahora_;
    u.hace = NADA;
    accesos_.remove_if([&](const Acceso &a) { return a.fase >= MSG4 && a.rnti == u.rnti; });
    std::erase_if(escuchas_, [&](const Escucha &e) { return e.que.ack && e.que.rnti == u.rnti; });
  }

  // Un módem conectado que vuelve por acceso aleatorio (TS 36.321, 5.1.5): lo que estuviera a medias se repite después
  void otro_acceso(Ue &u) {
    if (u.hace == ESPERA_ACK) {
      u.repite = true;
      u.intentos = std::max(u.intentos, 1);
    }
    if (u.hace == BAJAR || u.hace == ESPERA_ACK) u.hay_datos = true;
    u.hace = NADA;
    u.ndi_ul = u.ndi_dci;
    u.contencion = ahora_ - 1;
    std::erase_if(escuchas_, [&](const Escucha &e) { return e.que.rnti == u.rnti; });   // eso ya no lo va a transmitir
    di("acceso aleatorio del UE conectado %x: falta resolver la contencion", u.rnti);
  }

  // Hace rato que no hay datos y, preguntado después, no tenía nada. Con la celda llena, el que espera su turno no está ocioso
  bool ocioso(const Ue &u) const {
    return c_.inactividad && ahora_ - u.activo > c_.inactividad && u.vacio > u.activo && !u.hay_datos && u.hace != BAJAR;
  }

  // Qué toca con un módem
  void decidir(Ue &u) {
    if (!u.conectado) {
      u.sondeos = u.intentos = 0;
      u.hay_datos = u.repite = u.avisado = u.debe_acuse = u.sordo = false;
      u.estado_desde.reset();
      u.contencion.reset();
      if (u.duda) en_duda(u);
      return;
    }
    // Con la celda llena, la orden, sus repeticiones y el acuse esperan turno: el plazo corto es para cuando ya no se espera nada
    const bool en_curso = u.liberacion == EN_COLA ? u.hay_datos || u.hace == BAJAR
                        : u.liberacion == ENVIADA ? u.intentos > 0 : u.hace == SUBIR;
    if (u.liberacion == PEDIDA) {
      u.liberacion = EN_COLA;
      u.liberacion_desde = ahora_;
    } else if (u.liberacion != NO && ahora_ - u.liberacion_desde > (en_curso ? PERDIDO : SIN_CONFIRMAR)) {
      return soltar(u, "el modem no confirma nada");
    }
    if (u.liberacion == NO && ocioso(u)) {
      di("RNTI %x: %d s sin datos", u.rnti, c_.inactividad / 1000);
      u.activo = ahora_;
      e_.inactivo(u.rnti);
    }
    if (u.liberacion == NO && u.rlc.agotado() && !u.rota) {
      di("RNTI %x: no confirma lo que se le manda, conexion rota", u.rnti);
      u.rota = true;
      e_.perdido(u.rnti);
    }
    if (u.contencion) {
      if (ahora_ - *u.contencion > 1024) u.contencion.reset();
      return;
    }
    if (u.escuchando) {
      if (ahora_ < u.ul_fin + 12) return;
      u.escuchando = false;
      u.ul_ultima = ahora_;
      if (u.liberacion == ENTREGADA) return soltar(u, "entregada; no llega su estado RLC");
      if (u.hace == NADA && ++u.perdidas <= 12) {
        di("SUBIDA perdida, se repite el turno (%d)", u.perdidas);
        if (u.por_subir <= 0) u.por_subir = 60;
        u.hace = SUBIR;
      } else if (u.perdidas > 12) {
        u.por_subir = 0;                                             // no está: un turno de vez en cuando, por si vuelve
        u.debe_acuse = false;
        if (ahora_ > u.oido + PERDIDO && !u.avisado) {
          di("RNTI %x: %d s sin oirlo, se da por perdido", u.rnti, PERDIDO / 1000);
          u.avisado = true;
          e_.perdido(u.rnti);
        }
      }
      return;
    }
    if (u.hace != NADA || (ahora_ < pausa_ && ahora_ > u.oido + CALLADO) || (!u.hay_datos && ahora_ % 8)) return;
    if (!u.repite && !u.debe_acuse) u.rlc.plazos(ahora_);            // hasta que lo oiga y pueda contestar, no cuenta
    // Si hay cola, a quien debe un acuse le toca antes hablar (O50)
    const bool datos = u.rlc.datos() || (u.rlc.debe_estado() && u.rlc.falta_algo());
    if (u.hay_datos || (datos && !u.sordo && (!u.debe_acuse || nadie_espera()))) {
      u.hay_datos = false;
      u.sondeos = 0;
      u.estado_desde.reset();
      u.hace = BAJAR;
      return;
    }
    // Un estado RLC suelto, y sin prisa, espera un poco por si puede ir con datos
    if (!u.rlc.debe_estado()) u.estado_desde.reset();
    else if (!u.estado_desde) u.estado_desde = ahora_;
    else if (ahora_ - *u.estado_desde >= 64) {
      u.estado_desde.reset();
      u.hace = BAJAR;
      return;
    }
    if (u.por_subir > 0) {
      u.hace = SUBIR;
      u.sondeos = 0;
    } else if (!u.avisado && (u.debe_acuse || u.sordo || nadie_espera()) && (!u.ul_ultima || ahora_ > *u.ul_ultima + cada(u))) {
      u.sondeos++;                                                   // el acuse, a ver si está, o por si tiene algo y no lo ha dicho
      u.ul_ultima = ahora_;
      u.por_subir = 60;
      u.hace = SUBIR;
    }
  }
  bool nadie_espera() const {
    return accesos_.empty() && std::ranges::none_of(ues_, [](const Ue &u) { return u.hace == SUBIR || u.hace == BAJAR; });
  }
  static int cada(const Ue &u) { return u.perdidas > 12 ? SONDEO_AUSENTE : u.sondeos < 200 ? SONDEO : SONDEO_CALLADO; }
  void soltar(Ue &u, const char *motivo) {
    di("conexion liberada (%s)", motivo);
    u.conectado = u.escuchando = false;
    u.hace = NADA;
    u.por_subir = 0;
    u.liberacion = NO;
  }

  // El que está entrando tiene plazo: hasta dónde pueden llegar los datos de los demás para no quitarle su próximo turno
  Sf limite(Sf k0, bool bajada) const {
    const Sf t = c_.css_rmax[0] * c_.css_g;
    const bool espera = std::ranges::any_of(accesos_, [=](const Acceso &a) { return a.fase == MSG4 || (a.fase == RAR && !bajada); });
    return !espera ? INT64_MAX : (k0 + t - 1) / t * t + (bajada ? -1 : 15);
  }

  // Acceso aleatorio -------------------------------------------------------------------------------------------------
  int r_comun(int ce) const { return std::max(1, c_.css_rmax[ce] / 8); }

  // El NPDSCH de una DCI: el primer retardo con sitio
  std::optional<std::pair<int, Tramo>> hueco_datos(Sf fin_dci, int n, int rmax, int retardos) const {
    for (int i = 0; i < retardos; i++)
      if (const auto r = dl_.tras(fin_dci + RETARDO_DATOS, k0_datos(i, rmax), n)) return std::pair{i, *r};
    return {};
  }
  std::optional<std::pair<int, Subida::Turno>> hueco_ack(Sf fin_datos, int rep) const {
    for (int i = 0; i < 4; i++)
      if (const auto r = ul_.junto_al_nprach(fin_datos + RETARDO_ACK[i], 2 * rep)) return std::pair{r->tono + 4 * i, *r};
    return {};
  }

  struct Msg3 { Subida::Turno turno; int retardo; };

  // Un turno de Msg3 para cada uno, detrás del RAR; {} si no caben todos
  std::vector<Msg3> turnos_msg3(Sf fin_rar, std::size_t cuantos) const {
    Subida ul = ul_;
    std::vector<Msg3> r;
    for (int i = 0; i < 4 && r.size() < cuantos; i++)
      if (const auto t = ul.junto_al_nprach(fin_rar + RETARDO_MSG3[i] + 1, N_RU_MSG3[c_.msg3_mcs] * 8)) {
        ul.reservar(*t);
        r.push_back({*t, i});
      }
    if (r.size() < cuantos) r.clear();
    return r;
  }

  // Un RAR para los preámbulos de una ocasión. Si no caben todos, los últimos esperan al siguiente espacio común
  void responder(std::vector<Acceso *> &quienes, Sf k0) {
    const int ce = quienes[0]->ce, mcs = MCS_RAR[ce], rep = REP_DL[ce], rmax = c_.css_rmax[ce];
    const auto dci = dl_.candidato(k0, r_comun(ce), rmax);
    if (!dci) return;
    std::pair<int, Tramo> rar{};
    std::vector<Msg3> msg3;
    int i_sf = 0;
    for (std::size_t n = std::min<std::size_t>(quienes.size(), 4); n > 0 && msg3.empty(); n--) {
      for (i_sf = 0; i_sf < 7 && TBS_DL[mcs][i_sf] < int(n) * 7 * 8;) i_sf++;
      if (const auto h = hueco_datos(dci->fin, N_SF[i_sf] * rep, rmax, 8)) {
        rar = *h;
        msg3 = turnos_msg3(rar.second.fin, n);
      }
    }
    for (std::size_t i = 0; i < msg3.size(); i++) {
      quienes[i]->rnti = rnti_libre();
      if (!quienes[i]->rnti) { msg3.resize(i); break; }
      quienes[i]->fase = MSG3;                                       // desde aquí, ese RNTI está dado
    }
    if (msg3.empty()) return;

    // TS 36.321, 6.1.5 y 6.2.3-4: las cabeceras con los preámbulos y después, de cada uno, avance de tiempo (11 bits),
    // concesión del Msg3 (15 bits) y RNTI
    const std::size_t n = msg3.size();
    Pdu p(TBS_DL[mcs][i_sf] / 8);
    for (std::size_t i = 0; i < n; i++) {
      Acceso &a = *quienes[i];
      const auto &[turno, retardo] = msg3[i];
      const int avance = a.avance >> 2 & 0x7FF, concesion = 1 << 14 | turno.tono << 8 | retardo << 6 | c_.msg3_mcs;
      p[i] = (i + 1 < n ? 0x80 : 0) | 0x40 | (a.preambulo & 0x3F);
      std::uint8_t *q = &p[n + 6 * i];
      q[0] = avance >> 4;
      q[1] = avance << 4 | concesion >> 11;
      q[2] = concesion >> 3;
      q[3] = concesion << 5;
      q[4] = a.rnti >> 8;
      q[5] = a.rnti & 0xFF;
      di("RAR: DCI %lld-%lld, NPDSCH %lld-%lld, Msg3 %lld-%lld", (long long)dci->ini, (long long)dci->fin, (long long)rar.second.ini,
         (long long)rar.second.fin, (long long)turno.ini, (long long)turno.fin);
      ul_.reservar(turno);
      escuchas_.push_back({turno.ini + ESPERA_RX, {.ack = 0, .rnti = a.rnti, .bytes = 11,
          .dci = {.retardo = std::uint8_t(retardo), .mcs = std::uint8_t(c_.msg3_mcs), .ndi = 1, .dci_rep = 1, .tono = std::uint8_t(turno.tono)}}});
      a.hasta = turno.fin + c_.css_rmax[0] * c_.css_g + 16;
    }
    const nb_mac_dci_t d{.retardo = std::uint8_t(rar.first), .recurso = std::uint8_t(i_sf), .mcs = std::uint8_t(mcs), .rep = std::uint8_t(ce)};
    emitir_datos(*dci, k0, rar.second, quienes[0]->ra_rnti, 1, d, std::move(p));
  }

  void resolver(Acceso &a, Sf k0) {
    const int rmax = c_.css_rmax[a.ce];
    int i_sf = 0;
    while (TBS_DL[MCS_MSG4][i_sf] < int(a.msg4.size()) * 8) i_sf++;
    const auto dci = dl_.candidato(k0, r_comun(a.ce), rmax);
    if (!dci) return;
    const auto datos = hueco_datos(dci->fin, N_SF[i_sf] * REP_DL[a.ce], rmax, 8);
    if (!datos) return;
    const auto ack = hueco_ack(datos->second.fin, c_.ack_rep);
    if (!ack) return;
    di("MSG4: UE %x, DCI %lld-%lld, NPDSCH %lld-%lld, ACK %lld-%lld", a.rnti, (long long)dci->ini, (long long)dci->fin,
       (long long)datos->second.ini, (long long)datos->second.fin, (long long)ack->second.ini, (long long)ack->second.fin);
    const nb_mac_dci_t d{.retardo = std::uint8_t(datos->first), .recurso = std::uint8_t(i_sf), .mcs = MCS_MSG4,
                         .rep = std::uint8_t(a.ce), .ndi = 1, .ack = std::uint8_t(ack->first)};
    Pdu p(a.msg4.begin(), a.msg4.end());
    p.resize(TBS_DL[MCS_MSG4][i_sf] / 8);
    emitir_datos(*dci, k0, datos->second, a.rnti, 0, d, std::move(p));
    escuchar_ack(ack->second, a.rnti, d);
    a.fase = ACK_MSG4;
    a.envios++;
  }

  // El módem conectado que hizo un acceso espera una DCI N0 con su RNTI en el espacio común
  void turno_comun(Ue &u, Sf k0) {
    if (!subir(u, k0, r_comun(0), c_.css_rmax[0], u.por_subir > 0 ? u.por_subir : 60, true)) return;
    u.contencion.reset();
    di("contencion: DCI N0 en el espacio comun desde %lld, subida hasta %lld", (long long)k0, (long long)u.ul_fin);
  }

  // Datos de un módem ------------------------------------------------------------------------------------------------
  bool bajar(Ue &u, Sf k0) {
    const auto enviada = [&] { if (u.liberacion == EN_COLA) u.liberacion = ENVIADA, u.liberacion_desde = ahora_; };
    if (!u.repite && !juntar(u)) {                                   // entre tanto lo ha confirmado: ya no hay nada que mandar
      u.hace = NADA;
      enviada();
      return false;
    }
    u.repite = true;                                                 // si ahora no hay sitio, el mismo en el siguiente turno
    const int r = c_.uss_rmax;
    int i_sf = 0;
    while (TBS_DL[MCS_DATOS][i_sf] < int(u.bloque.size()) * 8) i_sf++;
    const auto dci = dl_.hueco(k0, r);
    if (!dci) return false;
    const auto datos = hueco_datos(dci->fin, N_SF[i_sf] * r, r, 1);
    if (!datos || datos->second.fin > limite(k0, true)) return false;
    const auto ack = hueco_ack(datos->second.fin, 1);
    if (!ack) return false;
    if (!u.intentos) u.ndi_dl = !u.ndi_dl;
    di("DATOS: UE %x, DCI %lld-%lld, NPDSCH %lld-%lld, ACK %lld-%lld, %zu bytes", u.rnti, (long long)dci->ini, (long long)dci->fin,
       (long long)datos->second.ini, (long long)datos->second.fin, (long long)ack->second.ini, (long long)ack->second.fin, u.bloque.size());
    const nb_mac_dci_t d{.recurso = std::uint8_t(i_sf), .mcs = MCS_DATOS, .rep = std::uint8_t(campo_rep_datos(r)), .ndi = u.ndi_dl,
                         .ack = std::uint8_t(ack->first), .dci_rep = std::uint8_t(campo_rep_dci(r, c_.uss_rmax))};
    emitir_datos(*dci, k0, datos->second, u.rnti, 3, d, u.bloque);
    escuchar_ack(ack->second, u.rnti, d);
    enviada();
    u.repite = false;
    u.hace = ESPERA_ACK;
    return true;
  }
  // El bloque siguiente: el estado RLC y, si cabe algo más, datos
  bool juntar(Ue &u) {
    const int cabe = TBS_DL[MCS_DATOS][7] / 8;
    std::array<std::uint8_t, TBS_DL[MCS_DATOS][7] / 8> a, b;
    const int na = u.rlc.saca(std::span(a).first(cabe - 3), ahora_);
    const int nb = cabe - 5 > na + 10 ? u.rlc.saca(std::span(b).first(cabe - 5 - na), ahora_) : 0;
    if (na + nb == 0) return false;
    if ((na && son_datos(a[0])) || (nb && son_datos(b[0]))) u.activo = ahora_;
    u.pide_acuse = (na && pide_acuse(a[0])) || (nb && pide_acuse(b[0]));
    Pdu &p = u.bloque;
    p.clear();
    for (const int n : {na, nb})
      if (n) p.insert(p.end(), {0x20 | SRB1BIS, std::uint8_t(n)});
    p.push_back(RELLENO);
    p.insert(p.end(), a.begin(), a.begin() + na);
    p.insert(p.end(), b.begin(), b.begin() + nb);
    int i = 0;
    while (i < 7 && TBS_DL[MCS_DATOS][i] < int(p.size()) * 8) i++;
    p.resize(TBS_DL[MCS_DATOS][i] / 8);
    return true;
  }

  nb_mac_concesion_t concesion_de(const Ue &u, int bytes, bool ndi) const {
    if (u.duda) return TURNO_DUDA;
    // Un bloque perdido se repite con el tamaño que tenía
    if ((c_.ul_adaptativa || c_.turno_sin_ack) && u.perdidas > 0 && ndi == u.ndi_dci && u.concesion.n_ru) return u.concesion;
    if (c_.ul_adaptativa) return concesion(bytes, u.senal.snr());
    constexpr int TOPE[4] = {3, 3, 6, 10};                           // el MCS que permite el margen de potencia
    const int tope = bytes == 10 || bytes == 31 ? 8 : TOPE[u.phr], bits = std::min(bytes, BITS_MAX / 8) * 8;
    int m = MCS_MIN, i = 0;
    while (m < tope && TBS[m - MCS_MIN][7] < bits) m++;
    while (i < 7 && TBS[m - MCS_MIN][i] < bits) i++;
    return {m, i, N_RU[i], TBS[m - MCS_MIN][i]};
  }
  bool subir(Ue &u, Sf k0, int r, int rmax, int bytes, bool comun = false) {
    const auto dci = dl_.candidato(k0, r, rmax);
    if (!dci) return false;
    const bool ndi = !u.ndi_ul;
    const nb_mac_concesion_t g = concesion_de(u, bytes, ndi);
    for (int i = 0; i < 4; i++) {
      const auto turno = ul_.datos(dci->fin + RETARDO_SUBIDA[i] + 1, 8 * g.n_ru);
      // En duda, que acabe antes de que se le repita el Msg4: si ya lo tenía, no puede oír y hablar a la vez
      if (!turno || (!comun && turno->fin > limite(k0, false) - (u.duda ? 17 : 0))) continue;
      const nb_mac_dci_t d{.retardo = std::uint8_t(i), .recurso = std::uint8_t(g.i_ru), .mcs = std::uint8_t(g.mcs), .ndi = ndi,
                           .dci_rep = std::uint8_t(campo_rep_dci(r, rmax)), .tono = std::uint8_t(turno->tono)};
      dl_.reservar(*dci);
      ul_.reservar(*turno);
      emisiones_.push_back({dci->ini, {.que = NB_MAC_DCI_N0, .rnti = u.rnti, .dci = d, .desde_k0 = int(dci->ini - k0),
                                       .rmax = comun ? rmax : 0}, {}});
      escuchas_.push_back({turno->ini + ESPERA_RX, {.ack = 0, .rnti = u.rnti, .bytes = g.tbs / 8, .dci = d}});
      u.concesion = g;
      u.ndi_dci = ndi;
      u.escuchando = true;
      u.ul_fin = turno->fin + ESPERA_RX;
      if (u.duda) di("RNTI %x: sin ACK del Msg4, turno %d por si esta conectado, %lld-%lld", u.rnti, u.perdidas + 1, (long long)turno->ini, (long long)turno->fin);
      return true;
    }
    return false;
  }

  // Salida ------------------------------------------------------------------------------------------------------------
  void emitir_datos(Tramo dci, Sf k0, Tramo datos, std::uint16_t rnti, int rnti_tipo, nb_mac_dci_t d, Pdu p) {
    dl_.reservar(dci);
    dl_.reservar(datos);
    emisiones_.push_back({dci.ini, {.que = NB_MAC_DCI_N1, .rnti = rnti, .rnti_tipo = rnti_tipo, .dci = d, .desde_k0 = int(dci.ini - k0)}, {}});
    const int bits = int(p.size()) * 8;
    emisiones_.push_back({datos.ini, {.que = NB_MAC_DATOS, .rnti = rnti, .rnti_tipo = 1, .dci = d, .bits = bits}, std::move(p)});
  }
  void escuchar_ack(Subida::Turno t, std::uint16_t rnti, nb_mac_dci_t d) {
    ul_.reservar(t);
    escuchas_.push_back({t.ini + ESPERA_RX, {.ack = 1, .rnti = rnti, .bytes = 0, .dci = d}});
  }

  // Alarga lo programable, por ventanas de los SIB. Lo que tiene su sitio fijo (SIB y avisos) se coloca antes que lo demás
  void ampliar(Sf hasta) {
    while (dl_.horizonte() < hasta) otra_ventana();
    colocar_avisos();
  }
  void otra_ventana() {
    const Sf i = dl_.horizonte();
    dl_.horizonte(i + c_.si_ventana);
    if (i / c_.si_ventana % c_.si_cada == 0) sib(i + c_.si_desfase);
  }
  void sib(Sf ini) {
    int quedan = (c_.si_bits <= 120 ? 2 : 8) * 4;                    // cuatro repeticiones
    std::vector<Tramo> trozos;
    for (Sf i = ini; quedan && i < ini + c_.si_ventana; i += c_.si_repeticion) {
      Tramo t{dl_.siguiente(i), i + 9};
      for (Sf j = i; quedan && j < i + 10; j++)
        if (dl_.util(j) && --quedan == 0) t.fin = j;
      trozos.push_back(t);
    }
    if (quedan) return;
    for (const Tramo &t : trozos) {
      dl_.reservar(t, true);
      emisiones_.push_back({t.ini, {.que = NB_MAC_DATOS, .rnti = 0xFFFF, .rnti_tipo = 1, .dci = {.recurso = 8, .mcs = 2},
                                    .bits = c_.si_bits, .pdu = c_.si}, {}});
    }
  }

  // Los avisos cuya ocasión ya se puede programar. La DCI va en la ocasión o, si no es de bajada o la ocupa un SIB, en la primera
  // subtrama que valga; los que acaban en la misma van juntos. El que llega cuando su sitio está dado a otro espera un ciclo
  void colocar_avisos() {
    const auto tramo = [&](Sf t, int n) {
      Tramo r = dl_.sin_si(t, n);
      for (; r.fin >= dl_.horizonte(); r = dl_.sin_si(t, n)) otra_ventana();
      return r;
    };
    for (;;) {
      const auto primero = std::ranges::min_element(avisos_, {}, &Aviso::ocasion);
      if (primero == avisos_.end() || primero->ocasion >= dl_.horizonte()) return;
      const Tramo dci = tramo(primero->ocasion, c_.aviso_rmax);
      const auto aqui = [&](const Aviso &x) { return x.ocasion <= dci.ini; };
      std::array<nb_mac_aviso_t, POR_AVISO> quienes;
      std::string indices;
      int n = 0;
      for (const Aviso &x : avisos_)
        if (aqui(x) && n < POR_AVISO) {
          quienes[n++] = x.quien;
          indices += ' ' + std::to_string(x.quien.indice);
        }
      Pdu p(TBS_DL[MCS_DATOS][7] / 8);
      const int bytes = e_.aviso(quienes.data(), n, p.data(), int(p.size()));
      int i_sf = 0;
      while (TBS_DL[MCS_DATOS][i_sf] < bytes * 8) i_sf++;
      const int rep = REP_AVISO * c_.aviso_rmax;
      const Tramo datos = tramo(dci.fin + RETARDO_DATOS, N_SF[i_sf] * rep);
      if (!dl_.solo_si(dci) || !dl_.solo_si(datos)) {
        for (Aviso &x : avisos_) if (aqui(x)) x.ocasion += 10 * c_.aviso_ciclo;
        continue;
      }
      int van = n;                                                   // los que no caben, en el ciclo siguiente
      std::erase_if(avisos_, [&](const Aviso &x) { return aqui(x) && van-- > 0; });
      if (bytes <= 0) { di("aviso que no se puede codificar"); continue; }
      di("AVISO a%s: DCI %lld-%lld, NPDSCH %lld-%lld", indices.c_str(), (long long)dci.ini, (long long)dci.fin, (long long)datos.ini, (long long)datos.fin);
      const nb_mac_dci_t d{.recurso = std::uint8_t(i_sf), .mcs = MCS_DATOS, .rep = std::uint8_t(campo_rep_datos(rep)),
                           .dci_rep = std::uint8_t(campo_rep_datos(c_.aviso_rmax))};   // TS 36.213 tabla 16.6-2, hasta Rmax 128
      p.resize(TBS_DL[MCS_DATOS][i_sf] / 8);
      const int bits = int(p.size()) * 8;
      dl_.reservar(dci);
      dl_.reservar(datos);
      emisiones_.push_back({dci.ini, {.que = NB_MAC_DCI_N2, .rnti = P_RNTI, .dci = d}, {}});
      emisiones_.push_back({datos.ini, {.que = NB_MAC_DATOS, .rnti = P_RNTI, .dci = d, .bits = bits}, std::move(p)});
    }
  }

  const nb_mac_orden_t &emitir() {
    orden_ = {};
    if (ahora_ % 10 == 0) orden_.bajada.que = NB_MAC_MIB;
    else if (dl_.sib1(ahora_)) orden_.bajada.que = NB_MAC_SIB1;
    std::erase_if(emisiones_, [&](Emision &x) {
      if (x.t > ahora_) return false;
      if (x.t == ahora_ && orden_.bajada.que == NB_MAC_NADA) {
        orden_.bajada = x.que;
        if (!x.pdu.empty()) {
          pdu_ = std::move(x.pdu);
          orden_.bajada.pdu = pdu_.data();
        }
      }
      return true;
    });
    std::erase_if(escuchas_, [&](const Escucha &x) {
      if (x.t == ahora_ && orden_.n_subidas < NB_MAC_SUBIDAS) orden_.subida[orden_.n_subidas++] = x.que;
      return x.t <= ahora_;
    });
    return orden_;
  }

  const nb_mac_config_t c_;
  const nb_mac_entorno_t e_;
  const rlc::Ajustes rlc_;
  Sf ahora_ = 0, pausa_ = 0;
  bool empezado_ = false;
  Bajada dl_;
  Subida ul_;
  std::list<Acceso> accesos_;
  unsigned n_accesos_ = 0;
  std::list<Ue> ues_, libres_;                                       // 65 KB cada uno: se reservan todos al arrancar
  std::uint32_t conexiones_ = 0;                                     // las que ha habido
  std::vector<Emision> emisiones_;
  std::vector<Escucha> escuchas_;
  std::vector<Aviso> avisos_;
  Pdu pdu_;
  nb_mac_orden_t orden_{};
};

}  // namespace nb::mac
