/* nextGeNBIot (2026): la configuración del eNB (nb/config) puesta en los mensajes de OAI. */
#ifndef NB_CONFIG_OAI_H
#define NB_CONFIG_OAI_H

#include "nb_config.h"
#include "intertask_interface.h"

/* Lee el .conf antes de que arranque ningún hilo. Si tiene un error, lo dice y termina el programa. */
void nb_config_arrancar(const char *archivo);

void nb_config_para_rrc(RrcConfigurationReq *r);
void nb_config_para_s1ap(s1ap_register_enb_req_t *r);

#endif
