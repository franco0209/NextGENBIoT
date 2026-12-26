/* nextGeNBIot (2026): la asociación SCTP con el MME. Un socket sin bloqueo; quien llama vigila el descriptor */
#ifndef ENLACE_SCTP_H
#define ENLACE_SCTP_H
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

typedef struct { int fd; } enlace_sctp_t;   /* fd = -1: cerrado */

typedef enum { SCTP_NADA, SCTP_LISTO, SCTP_DATOS, SCTP_CAIDO } sctp_suceso_t;

/* Empieza a conectar. propia: IP del eNB en S1 (NULL: la que toque). -1 si ya se sabe que no; por_que explica cualquier caída */
int sctp_abrir(enlace_sctp_t *e, const char *mme, const char *propia, uint16_t entrada, uint16_t salida);
void sctp_cerrar(enlace_sctp_t *e);
/* Lo siguiente que ha llegado; SCTP_NADA cuando no queda más. LISTO: *n son los flujos de salida. DATOS: *n bytes en b */
sctp_suceso_t sctp_leer(enlace_sctp_t *e, uint8_t *b, size_t cabe, size_t *n, uint16_t *flujo);
int sctp_enviar(enlace_sctp_t *e, uint16_t flujo, const uint8_t *b, size_t n);
const char *sctp_por_que(void);

#ifdef __cplusplus
}
#endif
#endif
