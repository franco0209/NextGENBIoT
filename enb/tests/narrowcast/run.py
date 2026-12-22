"""Run from any directory with Python 3, gcc and g++. No USRP or ASN.1 runtime required."""
import os
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[2]
rrc = root / "openair2/RRC/LITE"
source = (root / "openair2/RRC/NB/si_nb.c").read_text(encoding="utf8")
asn = (rrc / "MESSAGES/asn1_msg_NB_IoT.c").read_text(encoding="latin1")
getters = source[source.index("uint8_t *get_NB_IoT_MIB("):source.index("uint8_t *get_NB_IoT_SIB23(")]
lookup = asn[asn.index("static long nbiot_crs_seq_info("):asn.index("/*do_MIB_NB_NB_IoT*/")]
# Compile the real getters against a deterministic encoder double.
test = r"""
#include <assert.h>
#include <stdint.h>
#define AssertFatal(ok, ...) assert(ok)
#define LOG_E(...) ((void)0)
#include <string.h>
#define NBIOT_BCCH_BYTES 32
#define NBIOT_BCCH_TB_BYTES 85
typedef struct {
  uint8_t sizeof_MIB_NB_IoT, sizeof_SIB1_NB_IoT, sib1_hyper_msb;
  uint8_t MIB_NB_IoT[32], SIB1_NB_IoT[NBIOT_BCCH_TB_BYTES];
} rrc_eNB_carrier_data_NB_IoT_t;
typedef struct { int N_RB_DL[2], band[2], digits, tac; } config;
static struct instance {
  rrc_eNB_carrier_data_NB_IoT_t carrier[2];
  config configuration;
} state, *eNB_rrc_inst_NB_IoT = &state;
static int calls;
static int do_MIB_NB_IoT(rrc_eNB_carrier_data_NB_IoT_t *c, int bw, unsigned f, unsigned h){
  c->MIB_NB_IoT[0]=bw; c->MIB_NB_IoT[1]=f; c->MIB_NB_IoT[2]=h;
  return 5;
}
static int do_SIB1_NB_IoT(int mod,int cc,rrc_eNB_carrier_data_NB_IoT_t *c,config *cfg,unsigned h){
  assert(!mod && cfg==&state.configuration);
  ++calls;
  c->SIB1_NB_IoT[0]=cfg->band[cc]; c->SIB1_NB_IoT[1]=cfg->tac;
  c->SIB1_NB_IoT[2]=h>>2;
  return 20+cfg->digits;
}
""" + lookup + getters + r"""
int main(void){
  uint8_t n, *p;
  state.configuration=(config){{25,50},{8,28},3,17};
  assert(nbiot_crs_seq_info(25,22)==26);
  assert(nbiot_crs_seq_info(50,19)==8);
  assert(nbiot_crs_seq_info(25,22)==26);
  p=get_NB_IoT_MIB(1,0,0,&n);
  assert(n==5 && p[0]==50);
  p=get_NB_IoT_MIB(0,64,2,&n);
  assert(n==5 && p[0]==25 && p[1]==64 && p[2]==2);
  p=get_NB_IoT_SIB1(0,0,4,&n);
  assert(n==23 && p[0]==8 && p[1]==17 && p[2]==1);
  get_NB_IoT_SIB1(0,0,7,&n);
  assert(calls==1);
  state.configuration.digits=2;
  p=get_NB_IoT_SIB1(0,1,8,&n);
  assert(n==22 && p[0]==28 && p[2]==2);
  p=get_NB_IoT_SIB1(0,0,0,&n);
  assert(calls==3 && n==22 && p[2]==0);
  /* nextGeNBIot O8: al regenerar el SIB1, todo lo que sigue al mensaje queda a cero hasta el TBS maximo */
  memset(state.carrier[0].SIB1_NB_IoT, 0xAA, NBIOT_BCCH_TB_BYTES);
  p=get_NB_IoT_SIB1(0,0,12,&n);
  assert(calls==4 && p[0]==8);
  for (int k = 3; k < NBIOT_BCCH_TB_BYTES; k++) assert(p[k]==0);
}
"""
# Exercise the actual MAC assignments with a nonzero carrier and a sentinel
# field, catching both an omitted CC_id and a missing zero initializer.
mac = (root / "openair2/LAYER2/MAC/config_NB_IoT.c").read_text(encoding="latin1")
begin = mac.index("PHY_Config_NB_IoT_t phycfg")
end = mac.index("if (mac_inst->if_inst_NB_IoT->PHY_config_req)", begin)
config = """
#include <assert.h>
#include <stddef.h>
typedef struct {
    int mod_id, CC_id, rnti, get_MIB, get_COMMON, get_DEDICATED, extra;
    int *cfg;
} PHY_Config_NB_IoT_t;
int main(void) {
    struct { int config; } instance = {0}, *mac_inst = &instance;
    int Mod_idP = 1, CC_idP = 2, rntiP = 42, ded_flag = 0;
    void *radioResourceConfigCommon = &instance, *physicalConfigDedicated = NULL;
""" + mac[begin:end] + """
    assert(phycfg.mod_id == 1 && phycfg.CC_id == 2 && phycfg.rnti == 42);
    assert(phycfg.get_MIB && phycfg.get_COMMON && !phycfg.get_DEDICATED);
    assert(phycfg.cfg == &instance.config && !phycfg.extra);
    return 0;
}
"""
with tempfile.TemporaryDirectory() as tmp:
    path = Path(tmp)
    (path / "rrc.c").write_text(test, encoding="utf8")
    (path / "config.c").write_text(config, encoding="utf8")
    for compiler, std, src in [
        ("gcc", "c99", path/"rrc.c"),
        ("gcc", "c99", path/"config.c"),
        ("gcc", "c99", Path(__file__).with_name("tx_lead.c")),
        ("g++", "c++11", Path(__file__).with_name("x300.cpp")),
    ]:
        exe = path / (src.stem + ".exe")
        flags = ["-static"] if os.name == "nt" else []
        subprocess.run([compiler, "-std="+std, "-Wall", "-Wextra", "-Werror", *flags, str(src), "-o", str(exe)], check=True)
        subprocess.run([str(exe)], check=True)
        print(src.name, "PASS")
