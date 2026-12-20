#include <assert.h>
#include <stdint.h>
#include "../../targets/RT/USER/nb_tx_lead.h"

int main(void)
{
  assert(nb_tx_lead(0,1,1,"1") == 2);
  assert(nb_tx_lead(1,0,1,"1") == 3);
  assert(nb_tx_lead(1,1,0,"1") == 3);
  assert(nb_tx_lead(1,1,1,NULL) == 3);
  assert(nb_tx_lead(1,1,1,"0") == 3);
  assert(nb_tx_lead(1,1,1,"10") == 3);
  assert(nb_tx_lead(1,1,1,"1") == 4);
  return 0;
}
