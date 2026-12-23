"""Mide el detector NPRACH con otro módem subiendo datos por un tono vecino. Requiere g++ con C++20 y AVX2.

python3 nprach_vecino.py [SNR del preámbulo en dB, en 3,75 kHz ...]
"""
from pathlib import Path
import subprocess
import sys
import tempfile

aqui = Path(__file__).resolve().parent
fuente = (aqui.parents[1] / "openair1/PHY/LTE_TRANSPORT/nprach_NB_IoT.c").read_text(encoding="utf-8")
with tempfile.TemporaryDirectory() as tmp:
    (Path(tmp) / "nprach_actual.inc").write_text(
        fuente[fuente.index("/* NB_NPRACH_BEGIN"):fuente.index("/* NB_NPRACH_END */")], encoding="utf-8")
    exe = Path(tmp) / "prueba"
    subprocess.run(["g++", "-std=c++20", "-O3", "-march=haswell", "-Wall", "-include", "immintrin.h", "-I", tmp,
                    str(aqui / "nprach_vecino.cpp"), "-o", str(exe)], check=True)
    procesos = [subprocess.Popen([str(exe), snr], stdout=subprocess.PIPE, text=True) for snr in sys.argv[1:] or ["10", "20", "30"]]
    for p in procesos:
        print(p.communicate()[0])
        if p.returncode:
            sys.exit(p.returncode)
