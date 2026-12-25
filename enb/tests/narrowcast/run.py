"""Run from any directory with Python 3, gcc and g++. No USRP or ASN.1 runtime required."""
import os
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[2]
rrc = root / "openair2/RRC/LITE"
source = (root / "openair2/RRC/NB/si_nb.c").read_text(encoding="utf8")
asn = (rrc / "MESSAGES/asn1_msg_NB_IoT.c").read_text(encoding="latin1")
getters = source[source.index("const uint8_t *nb_si_mib("):source.index("void nb_si_iniciar(")]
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
typedef struct { int N_RB_DL[1], band, digits, tac; } config;
typedef struct {
  config conf;
  uint8_t pdu_mib[NBIOT_BCCH_BYTES], pdu_sib1[NBIOT_BCCH_TB_BYTES];
  uint8_t n_mib, n_sib1, hipertrama_sib1;
} nb_si_t;
static nb_si_t si;
static int calls;
static int do_MIB_NB_IoT(nb_si_t *c, int bw, unsigned f, unsigned h){
  c->pdu_mib[0]=bw; c->pdu_mib[1]=f; c->pdu_mib[2]=h;
  return 5;
}
static int do_SIB1_NB_IoT(nb_si_t *c, config *cfg, unsigned h){
  assert(cfg==&si.conf);
  ++calls;
  c->pdu_sib1[0]=cfg->band; c->pdu_sib1[1]=cfg->tac;
  c->pdu_sib1[2]=h>>2;
  return 20+cfg->digits;
}
""" + lookup + getters + r"""
int main(void){
  uint8_t n;
  const uint8_t *p;
  si.conf=(config){{25},8,3,17};
  assert(nbiot_crs_seq_info(25,22)==26);
  assert(nbiot_crs_seq_info(50,19)==8);
  p=nb_si_mib(0,0,&n);
  assert(n==5 && p[0]==25);
  p=nb_si_mib(64,2,&n);
  assert(n==5 && p[1]==64 && p[2]==2);
  p=nb_si_mib(65,2,&n);
  assert(n==5 && p[1]==64);
  p=nb_si_sib1(4,&n);
  assert(n==23 && p[0]==8 && p[1]==17 && p[2]==1);
  nb_si_sib1(7,&n);
  assert(calls==1);
  si.conf.digits=2;
  p=nb_si_sib1(0,&n);
  assert(calls==2 && n==22 && p[2]==0);
  /* nextGeNBIot O8: al regenerar el SIB1, todo lo que sigue al mensaje queda a cero hasta el TBS maximo */
  memset(si.pdu_sib1, 0xAA, NBIOT_BCCH_TB_BYTES);
  p=nb_si_sib1(12,&n);
  assert(calls==3 && p[0]==8);
  for (int k = 3; k < NBIOT_BCCH_TB_BYTES; k++) assert(p[k]==0);
}
"""
with tempfile.TemporaryDirectory() as tmp:
    path = Path(tmp)
    (path / "rrc.c").write_text(test, encoding="utf8")
    for compiler, std, src in [
        ("gcc", "c99", path/"rrc.c"),
        ("g++", "c++11", Path(__file__).with_name("x300.cpp")),
    ]:
        exe = path / (src.stem + ".exe")
        flags = ["-static"] if os.name == "nt" else []
        subprocess.run([compiler, "-std="+std, "-Wall", "-Wextra", "-Werror", *flags, str(src), "-o", str(exe)], check=True)
        subprocess.run([str(exe)], check=True)
        print(src.name, "PASS")
