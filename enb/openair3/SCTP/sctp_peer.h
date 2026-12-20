#ifndef NEXTGENBIOT_SCTP_PEER_H
#define NEXTGENBIOT_SCTP_PEER_H

#include <netinet/in.h>
#include <sys/socket.h>

union sctp_peer {
  struct sockaddr addr;
  struct sockaddr_in v4;
  struct sockaddr_in6 v6;
  struct sockaddr_storage storage;
};

/* ITTI recibe el puerto en orden de red. */
static inline int sctp_peer_port(const union sctp_peer *peer, socklen_t len, uint16_t *port)
{
  if (len > sizeof(*peer) || len < sizeof(sa_family_t)) return -1;
  if (peer->addr.sa_family == AF_INET && len >= sizeof(peer->v4))
    *port = peer->v4.sin_port;
  else if (peer->addr.sa_family == AF_INET6 && len >= sizeof(peer->v6))
    *port = peer->v6.sin6_port;
  else
    return -1;
  return 0;
}

#endif
