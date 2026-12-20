#ifndef NEXTGENBIOT_CCCH_NB_H
#define NEXTGENBIOT_CCCH_NB_H

#include <stdint.h>
#include "UL-CCCH-Message-NB.h"

/* El llamador libera el mensaje con ASN_STRUCT_FREE tras procesarlo. */
static inline UL_CCCH_Message_NB_t *nb_decode_msg3(const uint8_t *sdu, size_t size)
{
  if (!sdu || !size) return NULL;
  UL_CCCH_Message_NB_t *msg = NULL;
  asn_dec_rval_t result = uper_decode(NULL, &asn_DEF_UL_CCCH_Message_NB,
                                     (void **)&msg, sdu, size, 0, 0);
  if (result.code == RC_OK && msg &&
      msg->message.present == UL_CCCH_MessageType_NB_PR_c1 &&
      msg->message.choice.c1.present == UL_CCCH_MessageType_NB__c1_PR_rrcConnectionRequest_r13 &&
      msg->message.choice.c1.choice.rrcConnectionRequest_r13.criticalExtensions.present ==
          RRCConnectionRequest_NB__criticalExtensions_PR_rrcConnectionRequest_r13)
    return msg;

  if (msg) ASN_STRUCT_FREE(asn_DEF_UL_CCCH_Message_NB, msg);
  return NULL;
}

#endif
