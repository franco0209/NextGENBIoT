/* nextGeNBIot: el MAC propio visto desde el resto del eNB */
#ifndef MAC_NB_H
#define MAC_NB_H
#include <stdint.h>
#include "nb_mac.h"
#include "RRC/LITE/defs_NB_IoT.h"

void mac_nb_l2_iniciar(void);
void mac_nb_configurar(int cc, const rrc_eNB_carrier_data_NB_IoT_t *portadora);
void mac_nb_iniciar(const nb_mac_config_t *c);

uint32_t from_earfcn_NB_IoT(int eutra_bandP, uint32_t dl_earfcn, float m_dl);
int32_t get_uldl_offset_NB_IoT(int eutra_band);

#endif
