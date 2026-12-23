/* nextGeNBIot (2026): ver enlace_sctp.h */
#include <arpa/inet.h>
#include <errno.h>
#include <netinet/in.h>
#include <netinet/sctp.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>
#include "enlace_sctp.h"

enum { PUERTO = 36412, PPID_S1AP = 18 };
/* Un MME que deja de contestar (cable, corriente) se da por perdido a los 15-20 s: un latido cada 3 s y, desde el primero sin
 * respuesta, otro cada RTO (de 0,5 a 3 s) hasta diez. Con los valores del núcleo de Linux son minutos; con menos intentos, un
 * corte de red de pocos segundos echaría a todos los módems. Si el MME se cae o se reinicia, se sabe al momento */
enum { LATIDO_MS = 3000, INTENTOS = 10, RTO_INICIAL_MS = 1000, RTO_MIN_MS = 500, RTO_MAX_MS = 3000, INTENTOS_CONEXION = 3 };

static const char *motivo = "";
const char *sctp_por_que(void) { return motivo; }

static int caido(const char *por) { motivo = por; return -1; }

static socklen_t direccion(const char *ip, uint16_t puerto, struct sockaddr_storage *d)
{
  struct sockaddr_in *v4 = (struct sockaddr_in *)d;
  struct sockaddr_in6 *v6 = (struct sockaddr_in6 *)d;
  memset(d, 0, sizeof(*d));
  if (inet_pton(AF_INET, ip, &v4->sin_addr) == 1) {
    v4->sin_family = AF_INET;
    v4->sin_port = htons(puerto);
    return sizeof(*v4);
  }
  if (inet_pton(AF_INET6, ip, &v6->sin6_addr) == 1) {
    v6->sin6_family = AF_INET6;
    v6->sin6_port = htons(puerto);
    return sizeof(*v6);
  }
  return 0;
}

#define OPCION(fd, op, v) setsockopt(fd, IPPROTO_SCTP, op, &(v), sizeof(v))

int sctp_abrir(enlace_sctp_t *e, const char *mme, const char *propia, uint16_t entrada, uint16_t salida)
{
  struct sockaddr_storage d, yo;
  const socklen_t n = direccion(mme, PUERTO, &d);
  e->fd = -1;
  if (!n) return caido("la dirección del MME no vale");
  const int fd = socket(d.ss_family, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, IPPROTO_SCTP);
  if (fd < 0) return caido(strerror(errno));
  e->fd = fd;

  const int si = 1;
  const struct sctp_initmsg ini = {.sinit_num_ostreams = salida, .sinit_max_instreams = entrada,
                                   .sinit_max_attempts = INTENTOS_CONEXION, .sinit_max_init_timeo = RTO_MAX_MS};
  const struct sctp_rtoinfo rto = {.srto_initial = RTO_INICIAL_MS, .srto_min = RTO_MIN_MS, .srto_max = RTO_MAX_MS};
  const struct sctp_assocparams aso = {.sasoc_asocmaxrxt = INTENTOS};
  struct sctp_paddrparams cam;
  struct sctp_event_subscribe sucesos;
  memset(&cam, 0, sizeof(cam));
  cam.spp_hbinterval = LATIDO_MS;
  cam.spp_pathmaxrxt = INTENTOS;
  cam.spp_flags = SPP_HB_ENABLE;
  memset(&sucesos, 0, sizeof(sucesos));
  sucesos.sctp_data_io_event = sucesos.sctp_association_event = sucesos.sctp_shutdown_event = 1;
  if (OPCION(fd, SCTP_INITMSG, ini) || OPCION(fd, SCTP_RTOINFO, rto) || OPCION(fd, SCTP_ASSOCINFO, aso) ||
      OPCION(fd, SCTP_PEER_ADDR_PARAMS, cam) || OPCION(fd, SCTP_NODELAY, si) || OPCION(fd, SCTP_EVENTS, sucesos))
    return caido(strerror(errno));

  /* El puerto propio, cualquiera: con uno fijo no se puede volver a conectar hasta que el núcleo olvida la asociación anterior.
   * Si la IP configurada no es de esta máquina, se sale por la que toque, como hacía el fork */
  const socklen_t m = propia && *propia ? direccion(propia, 0, &yo) : 0;
  if (m && yo.ss_family == d.ss_family && bind(fd, (struct sockaddr *)&yo, m) != 0 && errno != EADDRNOTAVAIL) return caido(strerror(errno));
  if (connect(fd, (struct sockaddr *)&d, n) != 0 && errno != EINPROGRESS) return caido(strerror(errno));
  return 0;
}

void sctp_cerrar(enlace_sctp_t *e)
{
  if (e->fd >= 0) close(e->fd);
  e->fd = -1;
}

sctp_suceso_t sctp_leer(enlace_sctp_t *e, uint8_t *b, size_t cabe, size_t *n, uint16_t *flujo)
{
  int trozos = 0;
  while (e->fd >= 0) {
    struct sctp_sndrcvinfo de;
    int senales = 0;
    memset(&de, 0, sizeof(de));
    const int r = sctp_recvmsg(e->fd, b, cabe, NULL, NULL, &de, &senales);
    if (r < 0 && errno == EINTR) continue;
    if (r < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) return SCTP_NADA;
    if (r <= 0) { caido(r ? strerror(errno) : "el MME ha cerrado"); return SCTP_CAIDO; }
    if (!(senales & MSG_EOR)) { trozos = 1; continue; }   /* más largo de lo que S1AP permite: se tira entero */
    if (trozos) { trozos = 0; continue; }
    if (!(senales & MSG_NOTIFICATION)) {
      *n = (size_t)r;
      *flujo = de.sinfo_stream;
      return SCTP_DATOS;
    }
    union sctp_notification aviso;
    memset(&aviso, 0, sizeof(aviso));
    memcpy(&aviso, b, (size_t)r < sizeof(aviso) ? (size_t)r : sizeof(aviso));
    if (aviso.sn_header.sn_type == SCTP_SHUTDOWN_EVENT) { caido("el MME ha cerrado"); return SCTP_CAIDO; }
    if (aviso.sn_header.sn_type != SCTP_ASSOC_CHANGE) continue;
    switch (aviso.sn_assoc_change.sac_state) {
    case SCTP_COMM_UP:
      *n = aviso.sn_assoc_change.sac_outbound_streams;
      return SCTP_LISTO;
    case SCTP_CANT_STR_ASSOC: caido("nadie contesta"); return SCTP_CAIDO;
    case SCTP_RESTART: caido("el MME se ha reiniciado"); return SCTP_CAIDO;
    case SCTP_COMM_LOST: caido("se ha perdido el enlace"); return SCTP_CAIDO;
    default: caido("el MME ha cerrado"); return SCTP_CAIDO;
    }
  }
  return SCTP_NADA;
}

int sctp_enviar(enlace_sctp_t *e, uint16_t flujo, const uint8_t *b, size_t n)
{
  if (e->fd < 0) return -1;
  const struct sctp_sndrcvinfo info = {.sinfo_stream = flujo, .sinfo_ppid = htonl(PPID_S1AP)};
  const int r = sctp_send(e->fd, b, n, &info, MSG_NOSIGNAL);
  return r == (int)n ? 0 : caido(r < 0 ? strerror(errno) : "envío a medias");
}
