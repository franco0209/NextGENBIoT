/* Prueba opcional en Linux con SCTP e IPv6 habilitados, solo por loopback. */
#include "../../openair3/SCTP/sctp_peer.h"
#include <stdio.h>
#include <unistd.h>

#define CHECK(expr) do { if (!(expr)) { fprintf(stderr, "Falló %s\n", #expr); return 1; } } while (0)

static int check_peer(int family)
{
  union sctp_peer server = {0}, peer = {0}, local = {0};
  socklen_t len;
  if (family == AF_INET) {
    server.v4.sin_family = AF_INET;
    server.v4.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    len = sizeof(server.v4);
  } else {
    server.v6.sin6_family = AF_INET6;
    server.v6.sin6_addr = in6addr_loopback;
    len = sizeof(server.v6);
  }

  int listener = socket(family, SOCK_STREAM, IPPROTO_SCTP);
  int client = socket(family, SOCK_STREAM, IPPROTO_SCTP);
  CHECK(listener >= 0 && client >= 0);
  CHECK(bind(listener, &server.addr, len) == 0);
  CHECK(listen(listener, 1) == 0);
  CHECK(getsockname(listener, &server.addr, &len) == 0);
  CHECK(connect(client, &server.addr, len) == 0);

  len = sizeof(peer);
  int accepted = accept(listener, &peer.addr, &len);
  CHECK(accepted >= 0);
  uint16_t port = 0;
  CHECK(sctp_peer_port(&peer, len, &port) == 0);
  len = sizeof(local);
  CHECK(getsockname(client, &local.addr, &len) == 0);
  CHECK(port && port == (family == AF_INET ? local.v4.sin_port : local.v6.sin6_port));
  close(accepted);
  close(client);
  close(listener);
  printf("SCTP IPv%d PASS\n", family == AF_INET ? 4 : 6);
  return 0;
}

int main(void)
{
  return check_peer(AF_INET) || check_peer(AF_INET6);
}
