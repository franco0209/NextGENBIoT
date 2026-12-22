/* nextGeNBIot (2026): el RRC de NB-IoT dentro del eNB. La lógica está en nb/rrc; aquí, lo que la une a OAI. */
#ifndef RRC_NB_H
#define RRC_NB_H
#include <stdint.h>
#include "platform_types.h"
#include "RRC/LITE/defs_NB_IoT.h"

void *rrc_enb_task(void *args);
void nb_si_iniciar(const RrcConfigurationReq *configuracion);
#endif
