/* nextGeNBIot (2026): tarea S1AP del eNB NB-IoT. Une el núcleo (nb/s1ap), los mensajes (codec_s1ap) y el socket (enlace_sctp) con
 * el RRC, por las colas ITTI. Un eNB, un MME, y todo en este hilo: colas, socket y reloj entran por el mismo epoll.
 *
 * Los NAS viajan en copias: las libera quien recibe el mensaje. */
#include <stdlib.h>
#include <string.h>
#include <sys/timerfd.h>
#include <time.h>
#include <unistd.h>
#include "s1ap_nb.h"
#include "codec_s1ap.h"
#include "enlace_sctp.h"
#include "nb_ajustes.h"
#include "nb_mac.h"
#include "nb_s1ap.h"
#include "assertions.h"
#include "intertask_interface.h"
#include "UTIL/LOG/log.h"

enum { INSTANCIA = 0 };

static s1ap_register_enb_req_t conf;
static s1_celda_t celda;
static enlace_sctp_t enlace = {-1};
static int reloj_fd = -1, vigilado = -1;
static int caido;                /* un envío ha fallado: se atiende al volver al bucle, no a mitad de un mensaje */
static uint8_t buf[1 << 16], sale[S1_PDU_MAX];
static s1_mensaje_t mensaje;

static int64_t ahora(void)
{
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return (int64_t)t.tv_sec * 1000 + t.tv_nsec / 1000000;
}

static nas_pdu_t copia(s1_nas_t nas)
{
  nas_pdu_t c = {.buffer = malloc(nas.n ? nas.n : 1), .length = nas.n};
  AssertFatal(c.buffer != NULL, "sin memoria para un NAS de %u bytes\n", nas.n);
  if (nas.n) memcpy(c.buffer, nas.p, nas.n);
  return c;
}
static s1_nas_t leido(const nas_pdu_t *n) { return (s1_nas_t){n->buffer, n->length}; }

static void enviar(uint16_t flujo, size_t n, const char *que)
{
  if (!n) { LOG_E(S1AP, "%s: no se puede codificar\n", que); return; }
  if (!caido && sctp_enviar(&enlace, flujo, sale, n) != 0) caido = 1;
}

/* ---------------------------------------------------------------- lo que pide el núcleo */
static void conectar(void)
{
  const net_ip_address_t *m = &conf.mme_ip_address[0];
  const char *mme = m->ipv4 ? m->ipv4_address : m->ipv6_address;
  const int r = sctp_abrir(&enlace, mme, conf.enb_ip_address.ipv4_address, conf.sctp_in_streams, conf.sctp_out_streams);
  if (enlace.fd >= 0) itti_subscribe_event_fd(TASK_S1AP, vigilado = enlace.fd);
  if (r != 0) nb_s1ap_caido(ahora());
}

static void cerrar(void)
{
  LOG_W(S1AP, "sin MME en %s: %s. Se reintenta cada %d s\n",
        conf.mme_ip_address[0].ipv4 ? conf.mme_ip_address[0].ipv4_address : conf.mme_ip_address[0].ipv6_address, sctp_por_que(),
        NB_S1AP_REINTENTO_MS / 1000);
  if (vigilado >= 0) itti_unsubscribe_event_fd(TASK_S1AP, vigilado);
  vigilado = -1;
  caido = 0;
  sctp_cerrar(&enlace);
}

static void pedir_setup(void) { enviar(0, s1_cod_setup(sale, &celda), "S1 Setup Request"); }

static void servicio(int hay)
{
  static int avisado;
  /* El nombre entre paréntesis lo busca scripts/campo/sesion.sh de Narrowcast-NB: hasta leerlo no enciende el módem */
  LOG_W(S1AP, hay ? "enlace S1 en servicio (s1ap_eNB_handle_s1_setup_response)\n"
                  : "se ha perdido el MME: se liberan los modems conectados\n");
  if (!hay || avisado) return;
  avisado = 1;                   /* la celda se enciende con el primer MME y ya no se apaga */
  MessageDef *m = itti_alloc_new_message(TASK_S1AP, S1AP_REGISTER_ENB_CNF);
  S1AP_REGISTER_ENB_CNF(m).nb_mme = 1;
  itti_send_msg_to_task(TASK_ENB_APP, INSTANCIA, m);
}

static void soltar(uint32_t enb)
{
  MessageDef *m = itti_alloc_new_message(TASK_S1AP, S1AP_UE_CONTEXT_RELEASE_COMMAND);
  S1AP_UE_CONTEXT_RELEASE_COMMAND(m).eNB_ue_s1ap_id = enb;
  itti_send_msg_to_task(TASK_RRC_ENB, INSTANCIA, m);
}

static void pedir_liberacion(const nb_s1ap_conexion_t *c)
{
  enviar(c->flujo, s1_cod_pide_liberar(sale, c->mme, c->enb, 0), "UE Context Release Request");
}

/* ---------------------------------------------------------------- del MME */
static void a_rrc_portadores(const s1_mensaje_t *q, e_rab_t *e)
{
  for (int k = 0; k < q->n_portadores; k++) {
    const s1_portador_t *p = &q->portador[k];
    memset(&e[k], 0, sizeof(e[k]));
    e[k].e_rab_id = p->id;
    e[k].gtp_teid = p->teid;
    e[k].sgw_addr.length = p->bits;
    memcpy(e[k].sgw_addr.buffer, p->dir, sizeof(e[k].sgw_addr.buffer));
    if (p->nas.n) e[k].nas_pdu = copia(p->nas);
  }
}
_Static_assert(S1_MAX_PORTADORES <= S1AP_MAX_E_RAB, "los portadores de un mensaje caben en el del RRC");

/* El MME llama a un módem dormido. No pasa por el RRC, que de los dormidos no guarda nada: el MAC lo emite cuando escuche */
static void avisar(const s1_mensaje_t *q)
{
  const nb_mac_aviso_t a = {.indice = q->indice, .mmec = q->mmec, .m_tmsi = q->m_tmsi};
  int aqui = 0;
  for (int k = 0; k < q->n_zonas; k++) aqui |= q->zona[k].tac == celda.tac && !memcmp(q->zona[k].plmn.b, celda.plmn.b, 3);
  if (!aqui) LOG_W(S1AP, "aviso del MME para otra zona: se ignora\n");
  else if (!nb_ajustes()->paging) LOG_W(S1AP, "el MME llama al modem %02x%08x, pero paging esta apagado (NB_IoT_ajustes)\n", a.mmec, a.m_tmsi);
  else if (nb_mac_avisar(&a) != 0) LOG_W(S1AP, "demasiados avisos del MME a la vez: se descarta uno\n");
  else LOG_I(S1AP, "el MME llama al modem %02x%08x\n", a.mmec, a.m_tmsi);
}

static void del_mme(const s1_mensaje_t *q)
{
  const uint32_t enb = q->id.enb, mme = q->id.mme;
  switch (q->tipo) {
  case S1_SETUP_SI:
    nb_s1ap_setup(1, 0, ahora());
    return;

  case S1_SETUP_NO:
    LOG_W(S1AP, "el MME rechaza el S1 Setup (causa %d:%d): revisar MCC, MNC y TAC\n", q->causa.grupo, q->causa.valor);
    nb_s1ap_setup(0, q->espera_ms, ahora());
    return;

  case S1_NAS:
  case S1_CONTEXTO:
  case S1_PORTADORES: {
    if (!nb_s1ap_del_mme(enb, mme)) {
      LOG_W(S1AP, "mensaje %d del MME para una conexion que no existe (eNB %u, MME %u)\n", q->procedimiento, enb, mme);
      if (!nb_s1ap_del_rrc(enb)) enviar(0, s1_cod_error(sale, mme, enb), "Error Indication");
      return;
    }
    MessageDef *m;
    if (q->tipo == S1_NAS) {
      m = itti_alloc_new_message(TASK_S1AP, S1AP_DOWNLINK_NAS);
      S1AP_DOWNLINK_NAS(m).eNB_ue_s1ap_id = enb;
      S1AP_DOWNLINK_NAS(m).nas_pdu = copia(q->nas);
    } else if (q->tipo == S1_CONTEXTO) {
      m = itti_alloc_new_message(TASK_S1AP, S1AP_INITIAL_CONTEXT_SETUP_REQ);
      S1AP_INITIAL_CONTEXT_SETUP_REQ(m).eNB_ue_s1ap_id = enb;
      S1AP_INITIAL_CONTEXT_SETUP_REQ(m).nb_of_e_rabs = q->n_portadores;
      a_rrc_portadores(q, S1AP_INITIAL_CONTEXT_SETUP_REQ(m).e_rab_param);
    } else {
      m = itti_alloc_new_message(TASK_S1AP, S1AP_E_RAB_SETUP_REQ);
      S1AP_E_RAB_SETUP_REQ(m).eNB_ue_s1ap_id = enb;
      S1AP_E_RAB_SETUP_REQ(m).nb_e_rabs_tosetup = q->n_portadores;
      a_rrc_portadores(q, S1AP_E_RAB_SETUP_REQ(m).e_rab_setup_params);
    }
    itti_send_msg_to_task(TASK_RRC_ENB, INSTANCIA, m);
    return;
  }

  case S1_LIBERAR: {
    const nb_s1ap_conexion_t *c = nb_s1ap_por_mme(mme);
    if (q->id.hay_enb) {
      nb_s1ap_del_mme(enb, mme);   /* puede ser lo primero que dice de ella */
      if (!nb_s1ap_del_rrc(enb)) { /* ya no existe: para el MME, liberada */
        enviar(0, s1_cod_liberado(sale, mme, enb), "UE Context Release Complete");
        return;
      }
      soltar(enb);
    } else if (c) {
      soltar(c->enb);
    } else {
      LOG_W(S1AP, "orden de liberar una conexion que no existe (MME %u)\n", mme);
    }
    return;
  }

  case S1_REINICIO:
    LOG_W(S1AP, "Reset del MME (causa %d:%d): %d conexiones (0, todas)\n", q->causa.grupo, q->causa.valor, q->n_reinicio);
    if (q->n_reinicio == 0) nb_s1ap_soltar_todas();
    for (int k = 0; k < q->n_reinicio; k++) {
      const s1_par_t *p = &q->reinicio[k];
      const nb_s1ap_conexion_t *c = p->hay_mme && !p->hay_enb ? nb_s1ap_por_mme(p->mme) : NULL;
      if (p->hay_enb) nb_s1ap_soltar(p->enb);
      else if (c) nb_s1ap_soltar(c->enb);
    }
    enviar(0, s1_cod_reiniciado(sale, q->reinicio, q->n_reinicio), "Reset Acknowledge");
    return;

  case S1_ERROR:
    LOG_W(S1AP, "Error Indication del MME (causa %d:%d), eNB-UE-S1AP-ID %u\n", q->causa.grupo, q->causa.valor, enb);
    if (q->id.hay_enb) nb_s1ap_soltar(enb);   /* el MME no sabe seguir con ella (TS 36.413 10.6): que el modem vuelva a entrar */
    return;

  case S1_AVISO:
    avisar(q);
    return;

  case S1_OTRO:
    LOG_W(S1AP, "mensaje del MME sin atender: procedimiento %d\n", q->procedimiento);
  }
}

static void leer_socket(void)
{
  size_t n;
  uint16_t flujo;
  for (;;) {
    switch (sctp_leer(&enlace, buf, sizeof(buf), &n, &flujo)) {
    case SCTP_NADA:
      return;
    case SCTP_CAIDO:
      caido = 1;
      return;
    case SCTP_LISTO:
      LOG_I(S1AP, "asociacion SCTP con el MME: %d flujos de salida\n", (int)n);
      nb_s1ap_asociado((uint16_t)n, ahora());
      break;
    case SCTP_DATOS:
      if (s1_descodificar(buf, n, &mensaje) == 0) del_mme(&mensaje);
      else LOG_W(S1AP, "mensaje del MME de %d bytes que no se entiende (procedimiento %d)\n", (int)n, mensaje.procedimiento);
      s1_soltar(&mensaje);
      break;
    }
  }
}

/* ---------------------------------------------------------------- del RRC */
static void inicial(const s1ap_nas_first_req_t *q)
{
  const nb_s1ap_conexion_t *c = nb_s1ap_abrir(q->eNB_ue_s1ap_id);
  if (!c) {                      /* que no se quede conectado a nada: volverá a intentarlo */
    LOG_W(S1AP, "un modem quiere entrar y no hay MME que lo atienda: se libera\n");
    soltar(q->eNB_ue_s1ap_id);
    return;
  }
  if (nb_s1ap_sin_info_esm(q->nas_pdu.buffer, q->nas_pdu.length))
    LOG_I(S1AP, "Attach Request: se quita la peticion de informacion ESM\n");
  const ue_identity_t *u = &q->ue_identity;
  s1_inicial_t m = {.enb = c->enb, .nas = leido(&q->nas_pdu), .causa = q->establishment_cause,
                    .hay_tmsi = (u->presenceMask & UE_IDENTITIES_s_tmsi) != 0, .mmec = u->s_tmsi.mme_code, .m_tmsi = u->s_tmsi.m_tmsi,
                    .hay_gummei = (u->presenceMask & UE_IDENTITIES_gummei) != 0,
                    .g_plmn = s1_plmn(u->gummei.mcc, u->gummei.mnc, u->gummei.mnc_len),
                    .g_grupo = u->gummei.mme_group_id, .g_mmec = u->gummei.mme_code};
  enviar(c->flujo, s1_cod_inicial(sale, &celda, &m), "Initial UE Message");
}

static void contexto_hecho(const s1ap_initial_context_setup_resp_t *q, const nb_s1ap_conexion_t *c)
{
  s1_portador_t p[S1_MAX_PORTADORES];
  const int n = q->nb_of_e_rabs < S1_MAX_PORTADORES ? q->nb_of_e_rabs : S1_MAX_PORTADORES;
  memset(p, 0, sizeof(p));
  for (int k = 0; k < n; k++) {
    p[k].id = q->e_rabs[k].e_rab_id;
    p[k].teid = q->e_rabs[k].gtp_teid;
    p[k].bits = q->e_rabs[k].eNB_addr.length * 8;   /* el RRC la da en bytes */
    memcpy(p[k].dir, q->e_rabs[k].eNB_addr.buffer, sizeof(p[k].dir));
  }
  enviar(c->flujo, s1_cod_contexto(sale, c->mme, c->enb, p, n), "Initial Context Setup Response");
}

static void portadores_no(const s1ap_e_rab_setup_resp_t *q, const nb_s1ap_conexion_t *c)
{
  uint8_t ids[S1_MAX_PORTADORES];
  const int n = q->nb_of_e_rabs_failed < S1_MAX_PORTADORES ? q->nb_of_e_rabs_failed : S1_MAX_PORTADORES;
  for (int k = 0; k < n; k++) ids[k] = q->e_rabs_failed[k].e_rab_id;
  enviar(c->flujo, s1_cod_portadores_no(sale, c->mme, c->enb, ids, n), "E-RAB Setup Response");
}

/* La conexión de un mensaje del RRC, si el MME la conoce */
static const nb_s1ap_conexion_t *de(uint32_t enb, const char *que)
{
  const nb_s1ap_conexion_t *c = nb_s1ap_del_rrc(enb);
  if (!c) LOG_W(S1AP, "%s de una conexion que el MME no tiene (eNB-UE-S1AP-ID %u): se descarta\n", que, enb);
  return c;
}

static void configurar(const s1ap_register_enb_req_t *q)
{
  static const nb_s1ap_salida_t salida = {.conectar = conectar, .cerrar = cerrar, .pedir_setup = pedir_setup,
                                          .servicio = servicio, .soltar = soltar, .pedir_liberacion = pedir_liberacion};
  conf = *q;
  celda = (s1_celda_t){.plmn = s1_plmn(q->mcc, q->mnc, q->mnc_digit_length), .tac = q->tac, .enb = q->eNB_id & 0xFFFFF,
                       .drx = q->default_drx, .nombre = q->eNB_name};
  AssertFatal(q->nb_mme > 0, "falta la direccion del MME en la configuracion\n");
  if (q->nb_mme > 1) LOG_W(S1AP, "hay %d MME configurados: solo se usa el primero\n", q->nb_mme);
  AssertFatal(nb_s1ap_iniciar(&salida) == 0, "el nucleo S1AP no arranca\n");
  nb_s1ap_arrancar();
}

static void del_enb(MessageDef *m)
{
  const nb_s1ap_conexion_t *c;
  nb_s1ap_conexion_t era;
  switch (ITTI_MSG_ID(m)) {
  case TERMINATE_MESSAGE:
    itti_exit_task();
    break;

  case S1AP_REGISTER_ENB_REQ:
    configurar(&S1AP_REGISTER_ENB_REQ(m));
    break;

  case S1AP_NAS_FIRST_REQ:
    inicial(&S1AP_NAS_FIRST_REQ(m));
    free(S1AP_NAS_FIRST_REQ(m).nas_pdu.buffer);
    break;

  case S1AP_UPLINK_NAS:
    if ((c = de(S1AP_UPLINK_NAS(m).eNB_ue_s1ap_id, "NAS de subida")))
      enviar(c->flujo, s1_cod_nas(sale, &celda, c->mme, c->enb, leido(&S1AP_UPLINK_NAS(m).nas_pdu)), "Uplink NAS Transport");
    free(S1AP_UPLINK_NAS(m).nas_pdu.buffer);
    break;

  case S1AP_NAS_NON_DELIVERY_IND:
    if ((c = de(S1AP_NAS_NON_DELIVERY_IND(m).eNB_ue_s1ap_id, "NAS sin entregar")))
      enviar(c->flujo, s1_cod_no_entregado(sale, c->mme, c->enb, leido(&S1AP_NAS_NON_DELIVERY_IND(m).nas_pdu)), "NAS Non Delivery");
    free(S1AP_NAS_NON_DELIVERY_IND(m).nas_pdu.buffer);
    break;

  case S1AP_INITIAL_CONTEXT_SETUP_RESP:
    if ((c = de(S1AP_INITIAL_CONTEXT_SETUP_RESP(m).eNB_ue_s1ap_id, "Initial Context Setup Response")))
      contexto_hecho(&S1AP_INITIAL_CONTEXT_SETUP_RESP(m), c);
    break;

  case S1AP_E_RAB_SETUP_RESP:
    if ((c = de(S1AP_E_RAB_SETUP_RESP(m).eNB_ue_s1ap_id, "E-RAB Setup Response"))) portadores_no(&S1AP_E_RAB_SETUP_RESP(m), c);
    break;

  case S1AP_UE_CONTEXT_RELEASE_COMPLETE:   /* si no está, la había soltado S1AP por su cuenta: el MME no espera nada */
    if (nb_s1ap_cerrar(S1AP_UE_CONTEXT_RELEASE_COMPLETE(m).eNB_ue_s1ap_id, &era) && era.hay_mme)
      enviar(era.flujo, s1_cod_liberado(sale, era.mme, era.enb), "UE Context Release Complete");
    break;

  case S1AP_UE_CONTEXT_RELEASE_REQ: {
    const uint32_t enb = S1AP_UE_CONTEXT_RELEASE_REQ(m).eNB_ue_s1ap_id;
    if (!S1AP_UE_CONTEXT_RELEASE_REQ(m).inactivo) nb_s1ap_perdida(enb);
    else if ((c = nb_s1ap_del_rrc(enb)))                            /* sigue en pie hasta que lo mande el MME */
      enviar(c->flujo, s1_cod_pide_liberar(sale, c->mme, c->enb, 1), "UE Context Release Request");
    else {                                                          /* ni la tiene ni la va a soltar */
      LOG_W(S1AP, "el MME no ha contestado al primer mensaje de la conexion %u: se suelta\n", enb);
      nb_s1ap_soltar(enb);
    }
    break;
  }

  default:
    LOG_W(S1AP, "mensaje sin atender: %s\n", ITTI_MSG_NAME(m));
  }
}

static void poner_en_hora(void)
{
  int64_t ms;
  /* Una caída programa el reintento y un reintento puede volver a caer: hasta que no quede nada por hacer ahora */
  do {
    if (caido) nb_s1ap_caido(ahora());
    caido = 0;
    ms = nb_s1ap_reloj(ahora());
  } while (caido || ms == 0);
  struct itimerspec t = {.it_value = {.tv_sec = ms < 0 ? 0 : ms / 1000, .tv_nsec = ms < 0 ? 0 : ms % 1000 * 1000000}};
  timerfd_settime(reloj_fd, 0, &t, NULL);
}

void *s1ap_eNB_task(void *args)
{
  (void)args;
  reloj_fd = timerfd_create(CLOCK_MONOTONIC, TFD_NONBLOCK | TFD_CLOEXEC);
  AssertFatal(reloj_fd >= 0, "S1AP se queda sin reloj\n");
  itti_subscribe_event_fd(TASK_S1AP, reloj_fd);
  itti_mark_task_ready(TASK_S1AP);
  while (1) {
    MessageDef *m = NULL;
    uint64_t veces;
    itti_receive_msg(TASK_S1AP, &m);   /* vuelve también, sin mensaje, si hay algo en el socket o suena el reloj */
    if (m) {
      del_enb(m);
      itti_free(ITTI_MSG_ORIGIN_ID(m), m);
    }
    if (read(reloj_fd, &veces, sizeof(veces)) < 0) { /* no ha sonado */ }
    leer_socket();
    poner_en_hora();
  }
}
