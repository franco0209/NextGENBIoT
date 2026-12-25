/* nextGeNBIot: del MAC a la tarea RRC */
#ifndef MAC_MESSAGES_TYPES_H_
#define MAC_MESSAGES_TYPES_H_
#include <stdint.h>
#include "nb_rrc.h"

#define RRC_MAC_MSG3(mSGpTR)                    (mSGpTR)->ittiMsg.rrc_mac_msg3
#define RRC_MAC_SUBIDA(mSGpTR)                  (mSGpTR)->ittiMsg.rrc_mac_subida
#define RRC_MAC_UE_PERDIDO(mSGpTR)              (mSGpTR)->ittiMsg.rrc_mac_ue_perdido
#define RRC_MAC_UE_INACTIVO(mSGpTR)             (mSGpTR)->ittiMsg.rrc_mac_ue_inactivo

typedef struct { uint16_t rnti; uint8_t causa; uint32_t conexion; nb_rrc_identidad_t identidad; } RrcMacMsg3;   /* empieza una conexión */
typedef struct { uint16_t rnti; int n; uint8_t *sdu; } RrcMacSubida;   /* un mensaje entero del módem; lo libera quien lo recibe */
typedef struct { uint16_t rnti; } RrcMacUePerdido;    /* ya no contesta, o no confirma lo que se le manda */
typedef struct { uint16_t rnti; } RrcMacUeInactivo;   /* contesta, pero lleva un rato sin datos */

#endif
