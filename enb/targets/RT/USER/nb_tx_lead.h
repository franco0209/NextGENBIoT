#ifndef OAI_NB_TX_LEAD_H
#define OAI_NB_TX_LEAD_H
#include <string.h>

/* Only the synchronous FDD path completes n+4 before the next rx_rf().
 * The same offset must drive buffer selection and the hardware timestamp. */
static inline int nb_tx_lead(int single, int fdd, int full_phy, const char *mode)
{
  if (!single) return 2;
  return fdd && full_phy && mode && strcmp(mode, "1") == 0 ? 4 : 3;
}
#endif
