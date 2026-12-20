/***** includes *****/
#include "lfds700_misc_internal.h"

/***** defines *****/
#define LFDS700_PRNG_STATE_SIZE  16

/***** struct *****/
struct lfds700_misc_prng_big_slow_high_quality_state
{
  lfds700_pal_atom_t LFDS700_PAL_ALIGN(LFDS700_PAL_ATOMIC_ISOLATION_IN_BYTES)
    xorshift1024star_spinlock;

  // TRD : must be a 32 bit signed int
  int
    xorshift1024star_index;

  int long long unsigned
    xorshift1024star_state[LFDS700_PRNG_STATE_SIZE];
};

/***** locals *****/
struct lfds700_misc_prng_big_slow_high_quality_state
  pbshqs;

/***** private prototypes *****/
static void lfds700_misc_prng_internal_hash_murmurhash3( int long long unsigned *murmurhash3_state );
static void lfds700_misc_prng_internal_big_slow_high_quality_generate( struct lfds700_misc_prng_big_slow_high_quality_state *ps, lfds700_pal_uint_t *random_value );

