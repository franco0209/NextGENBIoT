// Narrowcast-NB: decode the actual BCCH bytes without starting the eNB.
#include <assert.h>
#include <stdarg.h>
#include "UTIL/LOG/log.h"
#include "RRC/LITE/MESSAGES/asn1_msg_NB_IoT.h"
#include "SystemInformation-NB.h"
#include <per_decoder.h>

// The standalone test has no ITTI logging thread.
void logRecord_mt(const char *file, const char *func, int line, int comp,
                  int level, const char *format, ...)
{
  va_list args;
  va_start(args, format);
  vfprintf(stderr, format, args);
  va_end(args);
}

static void check_sib1(unsigned tac, unsigned identity, int band, int digits, unsigned hfn)
{
  static rrc_eNB_carrier_data_NB_IoT_t carrier;
  uint8_t bytes[NBIOT_BCCH_BYTES] = {0};
  carrier.SIB1_NB_IoT = bytes;
  RrcConfigurationReq cfg = {0};
  cfg.frame_type[0] = FDD;
  cfg.mcc = 901;
  cfg.mnc = 7;
  cfg.mnc_digit_length = digits;
  cfg.tac = tac;
  cfg.cell_identity = identity;
  cfg.eutra_band[0] = band;

  unsigned size = do_SIB1_NB_IoT(0, 0, &carrier, &cfg, hfn);
  assert(size && size <= sizeof(bytes));
  void *decoded = NULL;
  asn_dec_rval_t rv = uper_decode_complete(NULL, &asn_DEF_BCCH_DL_SCH_Message_NB,
                                          &decoded, bytes, size);
  assert(rv.code == RC_OK && rv.consumed == size);
  BCCH_DL_SCH_Message_NB_t *msg = decoded;
  assert(msg->message.present == BCCH_DL_SCH_MessageType_NB_PR_c1);
  assert(msg->message.choice.c1.present ==
         BCCH_DL_SCH_MessageType_NB__c1_PR_systemInformationBlockType1_r13);
  SystemInformationBlockType1_NB_t *sib =
      &msg->message.choice.c1.choice.systemInformationBlockType1_r13;
  assert(sib->freqBandIndicator_r13 == band);
  assert(sib->hyperSFN_MSB_r13.size == 1 && sib->hyperSFN_MSB_r13.buf[0] == hfn >> 2);

  const BIT_STRING_t *area = &sib->cellAccessRelatedInfo_r13.trackingAreaCode_r13;
  const BIT_STRING_t *cell = &sib->cellAccessRelatedInfo_r13.cellIdentity_r13;
  assert(area->size == 2 && area->bits_unused == 0);
  assert(cell->size == 4 && cell->bits_unused == 4);
  assert(((unsigned)area->buf[0] << 8 | area->buf[1]) == tac);
  assert(((unsigned)cell->buf[0] << 20 | cell->buf[1] << 12 |
          cell->buf[2] << 4 | cell->buf[3] >> 4) == identity);

  PLMN_IdentityList_NB_r13_t *list = &sib->cellAccessRelatedInfo_r13.plmn_IdentityList_r13;
  assert(list->list.count == 1);
  PLMN_Identity_t *plmn = &list->list.array[0]->plmn_Identity_r13;
  assert(plmn->mnc.list.count == digits);
  for (int i = 0; i < digits; ++i)
    assert(*plmn->mnc.list.array[i] == (i == digits - 1 ? 7 : 0));
  ASN_STRUCT_FREE(asn_DEF_BCCH_DL_SCH_Message_NB, msg);
}

static void check_sib2(void)
{
  static rrc_eNB_carrier_data_NB_IoT_t carrier;
  uint8_t bytes[900] = {0};
  carrier.SIB23_NB_IoT = bytes;
  RrcConfigurationReq cfg = {0};

  unsigned size = do_SIB23_NB_IoT(0, 0, &carrier, &cfg);
  assert(size && size <= sizeof(bytes));
  void *decoded = NULL;
  asn_dec_rval_t rv = uper_decode_complete(NULL, &asn_DEF_BCCH_DL_SCH_Message_NB,
                                          &decoded, bytes, size);
  assert(rv.code == RC_OK && rv.consumed == size);
  BCCH_DL_SCH_Message_NB_t *msg = decoded;
  assert(msg->message.present == BCCH_DL_SCH_MessageType_NB_PR_c1);
  assert(msg->message.choice.c1.present ==
         BCCH_DL_SCH_MessageType_NB__c1_PR_systemInformation_r13);
  SystemInformation_NB_t *si = &msg->message.choice.c1.choice.systemInformation_r13;
  assert(si->criticalExtensions.present ==
         SystemInformation_NB__criticalExtensions_PR_systemInformation_r13);
  SystemInformation_NB_r13_IEs_t *ies = &si->criticalExtensions.choice.systemInformation_r13;
  assert(ies->sib_TypeAndInfo_r13.list.count == 2);
  assert(ies->sib_TypeAndInfo_r13.list.array[0]->present ==
         SystemInformation_NB_r13_IEs__sib_TypeAndInfo_r13__Member_PR_sib2_r13);
  RadioResourceConfigCommonSIB_NB_r13_t *rrc =
      &ies->sib_TypeAndInfo_r13.list.array[0]->choice.sib2_r13.radioResourceConfigCommon_r13;
  assert(rrc->nprach_Config_r13.rsrp_ThresholdsPrachInfoList_r13 == NULL);
  assert(rrc->nprach_Config_r13.nprach_ParametersList_r13.list.count == 1);
  assert(rrc->rach_ConfigCommon_r13.rach_InfoList_r13.list.count == 1);
  assert(rrc->npusch_ConfigCommon_r13.ack_NACK_NumRepetitions_Msg4_r13.list.count == 1);
  ASN_STRUCT_FREE(asn_DEF_BCCH_DL_SCH_Message_NB, msg);
}

int main(void)
{
  check_sib1(0x1234, 0xabcde01, 8, 2, 0);
  check_sib1(0xcafe, 0x1234567, 28, 3, 1023);
  check_sib2();
  puts("SIB1-NB & SIB2-NB PASS");
  return 0;
}
