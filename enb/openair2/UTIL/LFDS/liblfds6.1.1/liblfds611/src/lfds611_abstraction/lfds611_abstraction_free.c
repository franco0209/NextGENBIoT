/* Modificado para nextGeNBIot (2026). Retirada de codigo de OAI sin uso en el eNB NB-IoT. */
#include "lfds611_abstraction_internal_wrapper.h"





/****************************************************************************/

/* TRD : any OS except Windows kernel on any CPU with any compiler

         !WIN_KERNEL_BUILD  indicates not Windows kernel
*/

void lfds611_abstraction_free( void *memory )
{
  free( memory );

  return;
}





/****************************************************************************/

