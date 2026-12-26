/* nextGeNBIot (2026): codificación UPER con asn1c, común a los mensajes (codec_nb.c) y a la información de sistema (codec_si_nb.c). */
#ifndef CODEC_ASN_H
#define CODEC_ASN_H
#include <string.h>
#include "asn_application.h"
#include "per_encoder.h"

/* Bytes escritos en pdu, o 0 si no cabe o no se puede codificar. El resto de pdu queda a cero */
static inline size_t codificar(asn_TYPE_descriptor_t *tipo, void *m, uint8_t *pdu, size_t max)
{
  memset(pdu, 0, max);
  const asn_enc_rval_t r = uper_encode_to_buffer(tipo, m, pdu, max);
  return r.encoded > 0 ? (size_t)(r.encoded + 7) / 8 : 0;
}
#endif
