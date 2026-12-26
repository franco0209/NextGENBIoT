/* nextGeNBIot, núcleo propio: el control del eNB. Une la radio con el MME: lleva las conexiones RRC (nb/rrc) y el enlace S1
 * (nb/s1ap), los mensajes ASN.1 de los dos y el socket SCTP. Todo en un hilo, el de main, sin colas por dentro (docs/control.md).
 *
 * El hilo de radio nunca espera por él: deja lo suyo en una cola sin cerrojos y sigue. */
#ifndef NB_CONTROL_H
#define NB_CONTROL_H
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

/* Antes de crear ningún hilo: todos heredan que SIGINT y SIGTERM las atienda este. encender: hay MME por primera vez */
void nb_control_abrir(void (*encender)(void));
/* No vuelve hasta que se pide parar, con una señal o con nb_control_parar */
void nb_control_correr(void);
void nb_control_parar(void);      /* desde cualquier hilo */

/* Para nb_mac_entorno_t, en el hilo de radio */
const uint8_t *nb_control_msg3(uint16_t rnti, uint32_t conexion, const uint8_t *ccch, int n);
void nb_control_sube(uint16_t rnti, const uint8_t *sdu, int n);
void nb_control_perdido(uint16_t rnti);
void nb_control_inactivo(uint16_t rnti);

#ifdef __cplusplus
}
#endif
#endif
