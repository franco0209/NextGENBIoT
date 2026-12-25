/* nextGeNBIot (2026): información de sistema NB-IoT (MIB-NB, SIB1-NB, SIB2/3-NB). Una sola celda. */
#ifndef SI_NB_H
#define SI_NB_H
#include <stdint.h>
#include "intertask_interface.h"
#include "BCCH-BCH-Message-NB.h"
#include "BCCH-DL-SCH-Message-NB.h"

enum { NBIOT_BCCH_BYTES = 32, NBIOT_BCCH_TB_BYTES = 85 };   /* sitio para codificar; TBS máximo (680 bits): el resto, a cero (O8) */

typedef struct {
  RrcConfigurationReq conf;
  BCCH_BCH_Message_NB_t mib;
  BCCH_DL_SCH_Message_NB_t mensaje_sib1, mensaje_sib23;
  SystemInformationBlockType2_NB_r13_t *sib2;      /* dentro de mensaje_sib23 */
  uint8_t pdu_mib[NBIOT_BCCH_BYTES], pdu_sib1[NBIOT_BCCH_TB_BYTES], pdu_sib23[NBIOT_BCCH_TB_BYTES];
  uint8_t n_mib, n_sib1, hipertrama_sib1;          /* bytes, y los 8 bits altos de la hipertrama que anuncia el SIB1 */
} nb_si_t;

void nb_si_iniciar(const RrcConfigurationReq *configuracion);

/* En el hilo de radio: lo que toca emitir en esa trama */
const uint8_t *nb_si_mib(uint32_t trama, uint32_t hipertrama, uint8_t *n);
const uint8_t *nb_si_sib1(uint32_t hipertrama, uint8_t *n);
#endif
