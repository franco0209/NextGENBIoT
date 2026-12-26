/* nextGeNBIot (2026): lee el .conf (nb/config) y lo da como lo espera el codificador de los SIB, que es de OAI. */
#ifndef NB_CONFIG_OAI_H
#define NB_CONFIG_OAI_H

#include "nb_config.h"
#include "RRC/NB/si_nb.h"

/* Lee el .conf antes de que arranque ningún hilo. Si tiene un error, lo dice y termina el programa. */
void nb_config_arrancar(const char *archivo);

void nb_config_para_rrc(RrcConfigurationReq *r);

#endif
