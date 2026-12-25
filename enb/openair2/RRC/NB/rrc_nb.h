/* nextGeNBIot (2026): el RRC de NB-IoT dentro del eNB. La lógica está en nb/rrc; aquí, lo que la une a OAI. */
#ifndef RRC_NB_H
#define RRC_NB_H
#include <stdint.h>

/* La celda entera: RRC, información de sistema y MAC. Antes de crear los hilos: la radio la usa desde que arranca (O52) */
void rrc_nb_configurar(void);
void *rrc_enb_task(void *args);

/* Del MAC (nb_mac_entorno_t), en el hilo de radio: pasan a la tarea, menos el Msg4, que se contesta en el acto */
const uint8_t *rrc_nb_msg3(uint16_t rnti, uint32_t conexion, const uint8_t *ccch, int n);
void rrc_nb_sube(uint16_t rnti, const uint8_t *sdu, int n);
void rrc_nb_perdido(uint16_t rnti);
void rrc_nb_inactivo(uint16_t rnti);
#endif
