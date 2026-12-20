#ifndef NEXTGENBIOT_RA_SIZES_H
#define NEXTGENBIOT_RA_SIZES_H

/* Msg3 retransmitido ocupa 11 bytes. La tabla de recursos tiene ocho columnas. */
static inline unsigned nb_msg3_units(unsigned mcs)
{
  for (unsigned i = 0; i < sizeof(RU_table) / sizeof(RU_table[0]); ++i)
    if (get_TBS_UL_NB_IoT(mcs, 1, i) >= 11)
      return RU_table[i];
  return 0;
}

static inline unsigned nb_msg4_tbs(unsigned bytes, unsigned mcs, uint32_t *index)
{
  if (!bytes || bytes > get_max_tbs(mcs)) return 0;
  return get_tbs(bytes, mcs, index);
}

static inline unsigned nb_msg3_delay(unsigned index)
{
  return 9 + msg3_scheduling_delay_table[index];
}

#endif
