#ifndef OAI_NB_TX_LEAD_H
#define OAI_NB_TX_LEAD_H

/* Only the synchronous FDD path completes n+4 before the next rx_rf().
 * The same offset must drive buffer selection and the hardware timestamp.
 * nextGeNBIot E4b: lead4 is the tx_adelanto_4 setting (nb_ajustes.h), no longer the OAI_NB_TX4 string. */
static inline int nb_tx_lead(int single, int fdd, int full_phy, int lead4)
{
  if (!single) return 2;
  return fdd && full_phy && lead4 ? 4 : 3;
}
#endif
