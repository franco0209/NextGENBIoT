#!/usr/bin/env python3
"""En qué funciones se va la CPU del hilo de radio: lee perfil.txt y simbolos.txt de una captura con PERFIL=1.

Uso: perfil.py CAPTURA [N]      (N: cuántas funciones mostrar; 25 por defecto)

Conviene grabar con SIN_RITMO=1. Al ritmo real, el muestreo (cada 1 ms de CPU) y la subtrama (1 ms) van casi
a la par y el reparto sale sesgado. Una función integrada (inline) cuenta en la que la llama.
"""
import bisect
import collections
import os
import sys


def main():
    if len(sys.argv) not in (2, 3):
        raise SystemExit(__doc__)
    captura, n = sys.argv[1], int(sys.argv[2]) if len(sys.argv) == 3 else 25
    direcciones, nombres = [], []
    with open(os.path.join(captura, "simbolos.txt"), encoding="utf-8", errors="replace") as f:
        for linea in f:
            partes = linea.split(maxsplit=2)
            if len(partes) == 3 and partes[1] in "tTwW":
                direcciones.append(int(partes[0], 16))
                nombres.append(partes[2].strip())
    cuenta = collections.Counter()
    with open(os.path.join(captura, "perfil.txt"), encoding="utf-8") as f:
        for linea in f:
            pc = linea.strip()
            if ":" in pc:
                cuenta[pc] += 1
            else:
                i = bisect.bisect_right(direcciones, int(pc, 16)) - 1
                cuenta[nombres[i] if i >= 0 else "?"] += 1
    total = sum(cuenta.values())
    print(f"{total} muestras")
    for nombre, veces in cuenta.most_common(n):
        print(f"{100 * veces / total:6.1f} %  {nombre}")


if __name__ == "__main__":
    main()
