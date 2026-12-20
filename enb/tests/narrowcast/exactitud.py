"""Las rutas de radio aceleradas dan lo mismo, bit a bit, que las que salieron al aire el 16-12-2026.

Ejecutar desde cualquier directorio con Python 3 y gcc, en una CPU con AVX2. No necesita radio ni el resto del eNB:
saca de las fuentes los bloques NB_NPRACH, NB_UL_REDEMOD y NB_ESCALAR_IQ y los compila junto a referencia/ con las opciones del eNB.
"""
from pathlib import Path
import subprocess
import tempfile

aqui = Path(__file__).resolve().parent
phy = aqui.parents[1] / "openair1/PHY/LTE_TRANSPORT"
OPCIONES = ["-std=gnu99", "-O2", "-g", "-mavx2", "-msse4.1", "-mssse3", "-funroll-loops", "-fno-strict-aliasing", "-Wall"]

with tempfile.TemporaryDirectory() as tmp:
    tmp = Path(tmp)
    nprach = (phy / "nprach_NB_IoT.c").read_text(encoding="utf-8")
    (tmp / "nprach_actual.inc").write_text(
        "#include <immintrin.h>\n" + nprach[nprach.index("/* NB_NPRACH_BEGIN"):], encoding="utf-8")
    ul = (phy / "ulsch_demodulation_NB_IoT.c").read_text(encoding="latin1")
    (tmp / "redemod_actual.inc").write_text(
        ul[ul.index("/* NB_UL_REDEMOD_BEGIN"):ul.index("/* NB_UL_REDEMOD_END */")], encoding="utf-8")
    enb = (aqui.parents[1] / "targets/RT/USER/lte-enb.c").read_text(encoding="latin1")
    (tmp / "escala_actual.inc").write_text(
        enb[enb.index("/* NB_ESCALAR_IQ_BEGIN"):enb.index("/* NB_ESCALAR_IQ_END */")], encoding="utf-8")
    variantes = (("campo", []), ("cfo", ["-DSOLO_REDEMOD", "-DCFO=137.5", "-Wno-unused-function"]))
    compilar = [subprocess.Popen(["gcc", *OPCIONES, *extra, "-I", str(tmp), "-I", str(aqui / "referencia"),
                                  str(aqui / "exactitud.c"), "-o", str(tmp / nombre), "-lm"])
                for nombre, extra in variantes]
    assert not any([p.wait() for p in compilar]), "no compila"
    for nombre, _ in variantes:     # de una en una: también miden tiempos
        subprocess.run([str(tmp / nombre)], check=True)
print("exactitud PASS")
