/* Modificado para nextGeNBIot (2026). Retirada de codigo de OAI sin uso en el eNB NB-IoT. */
#include "lfds611_abstraction_internal_body.h"





/****************************************************************************/





/****************************************************************************/





/****************************************************************************/
#if (__GNUC__ >= 4 && __GNUC_MINOR__ >= 1 && __GNUC_PATCHLEVEL__ >= 0)

/* TRD : any OS on any CPU with GCC 4.1.0 or better

         GCC 4.1.0 introduced the __sync_*() atomic intrinsics

         __GNUC__ / __GNUC_MINOR__ / __GNUC_PATCHLEVEL__  indicates GCC and which version
*/

static LFDS611_INLINE lfds611_atom_t lfds611_abstraction_increment( volatile lfds611_atom_t *value )
{
  lfds611_atom_t
  rv;

  assert( value != NULL );

  // TRD : no need for casting here, GCC has a __sync_add_and_fetch() for all native types

  LFDS611_BARRIER_COMPILER_FULL;

  rv = (lfds611_atom_t) __sync_add_and_fetch( value, 1 );

  LFDS611_BARRIER_COMPILER_FULL;

  return( rv );
}

#endif

