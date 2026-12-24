"""Mide el detector NPRACH con otro módem subiendo datos por un tono vecino. Requiere g++ con C++20 y AVX2.

python3 nprach_vecino.py [SNR del preámbulo en dB, en 3,75 kHz ...]
"""
from pathlib import Path
import subprocess
import sys
import tempfile

aqui = Path(__file__).resolve().parent
with tempfile.TemporaryDirectory() as tmp:
    exe = Path(tmp) / "prueba"
    subprocess.run(["g++", "-std=c++20", "-O3", "-march=haswell", "-Wall", str(aqui / "nprach_vecino.cpp"), "-o", str(exe)], check=True)
    procesos = [subprocess.Popen([str(exe), snr], stdout=subprocess.PIPE, text=True) for snr in sys.argv[1:] or ["10", "20", "30"]]
    for p in procesos:
        print(p.communicate()[0])
        if p.returncode:
            sys.exit(p.returncode)
