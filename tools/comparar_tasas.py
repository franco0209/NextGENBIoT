"""Compara capturas de radio falsa de 25 y 6 PRB con la misma ventana de IQ."""
import argparse
from pathlib import Path

import numpy as np


def simbolos(ruta, fft, primero):
    n = fft * 15
    idx = np.loadtxt(ruta / "iq.idx", dtype=np.int64, ndmin=2)
    raw = np.fromfile(ruta / "iq.raw", dtype="<i2")
    if (not len(idx) or raw.size != 2 * len(idx) * n or np.any(idx[:, 1] != n)
            or np.any(idx[:, 0] % n) or np.any(np.diff(idx[:, 0]) != n)):
        raise ValueError(f"{ruta}: se requieren subtramas completas y consecutivas")
    iq = (raw[::2] + 1j * raw[1::2]).reshape(-1, n)
    bloques = []
    inicio = 0
    for l in range(14):
        inicio += fft * (10 if l % 7 == 0 else 9) // 128
        espectro = np.fft.fft(iq[:, inicio:inicio + fft], axis=1) / fft
        # Deshacer la fase acumulada por los prefijos en el centro del ancla.
        fase = np.exp(-2j * np.pi * (primero + 5.5) * inicio / fft)
        bloques.append(espectro[:, primero:primero + 12] * fase)
        inicio += fft
    return idx[:, 0] // n, np.stack(bloques, axis=1)


def comparar(referencia, nueva):
    t, a = simbolos(referencia, 512, 115)
    u, b = simbolos(nueva, 128, 25)
    if not np.array_equal(t, u):
        raise ValueError("Las ventanas de captura no coinciden")
    energia = np.sum(abs(a)**2, axis=(1, 2))
    if not energia.sum():
        raise ValueError("Referencia sin señal")
    error = np.sum(abs(a - b)**2, axis=(1, 2))
    global_rms = np.sqrt(error.sum() / energia.sum())
    peor = np.sqrt(error / np.maximum(energia, 1)).max()
    print(f"{len(t)} subtramas desde {t[0]}, error RMS {global_rms:.3%}, máximo por subtrama {peor:.3%}")
    return global_rms < 0.01 and peor < 0.01


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("referencia", type=Path)
    parser.add_argument("nueva", type=Path)
    args = parser.parse_args()
    raise SystemExit(0 if comparar(args.referencia, args.nueva) else 1)
