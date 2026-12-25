/* nextGeNBIot: el MAC propio visto desde el resto del eNB */
#ifndef MAC_NB_H
#define MAC_NB_H
#include <stdint.h>
#include "nb_mac.h"
#include "nb_radio.h"
#include "RRC/NB/si_nb.h"

void mac_nb_configurar(const nb_si_t *si);
void mac_nb_iniciar(const nb_mac_config_t *c);

const nb_mac_orden_t *mac_nb_turno(uint32_t t, const nb_radio_recibido_t *r);   /* nb_radio_entorno_t */

#endif
