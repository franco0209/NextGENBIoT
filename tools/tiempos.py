#!/usr/bin/env python3
"""Resume tiempos.txt de una o varias capturas: cuánto tarda el hilo de radio en procesar cada subtrama.

Uso: tiempos.py CAPTURA [CAPTURA...] [--desde MARCA] [--periodo SUBTRAMAS]

Una subtrama dura 1 ms. El hilo de radio lee, procesa y transmite, así que si la suma no cabe en ese milisegundo
la lectura siguiente llega tarde y, con un USRP, las muestras se acumulan: es la presión que acaba en RX OVERFLOW.
«CPU» es el tiempo de CPU del hilo (lo estable entre ejecuciones); «ocupado» incluye esperas y expulsiones.
Con --periodo (por ejemplo 320, la ventana NPRACH) busca la subtrama del periodo con mayor mediana de ocupación.
Las cifras son de la máquina donde se grabó: solo sirven para comparar capturas hechas en la misma.
"""
import argparse
import os
import sys

TTI = 7680


def leer(directorio, desde):
    filas = []
    ruta = os.path.join(directorio, "tiempos.txt")
    with open(ruta, encoding="ascii") as f:
        for numero, linea in enumerate(f, 1):
            partes = linea.split()
            if len(partes) != 4:
                raise SystemExit(f"{ruta}:{numero}: línea mal formada: {linea.strip()!r}")
            marca, ocupado, cpu, retraso = map(int, partes)
            if marca >= desde:
                filas.append((marca, ocupado / 1e3, cpu / 1e3, retraso / 1e3))
    if not filas:
        raise SystemExit(f"{ruta}: no hay medidas a partir de la marca {desde}")
    return filas


def memoria(directorio, desde):
    """Crecimiento de la memoria residente en kB por segundo de señal, a partir de memoria.txt (None si no hay)."""
    ruta = os.path.join(directorio, "memoria.txt")
    if not os.path.exists(ruta):
        return None
    with open(ruta, encoding="ascii") as f:
        puntos = [tuple(map(int, l.split())) for l in f]
    puntos = [p for p in puntos if p[0] >= desde]
    puntos = puntos[len(puntos) // 2:]      # la primera mitad es calentamiento: búferes que se reservan una vez
    if len(puntos) < 2:
        return None
    segundos = (puntos[-1][0] - puntos[0][0]) / TTI / 1000
    return (puntos[-1][1] - puntos[0][1]) / segundos, puntos[-1][1] / 1024, segundos


def percentil(ordenados, p):
    return ordenados[min(len(ordenados) - 1, int(p * len(ordenados)))]


def main():
    p = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    p.add_argument("capturas", nargs="+")
    p.add_argument("--desde", type=int, default=5 * 1000 * TTI, help="ignorar el arranque (por defecto, 5 s)")
    p.add_argument("--periodo", type=int, default=320, help="subtramas del periodo que se busca (0 = no buscar)")
    a = p.parse_args()
    print(f"{'captura':<26}{'subtramas':>10}{'CPU media':>11}{'mediana':>9}{'p99':>8}{'p99,9':>8}{'máx':>9}"
          f"{'>1 ms':>7}{'tarde':>7}{'ocup. máx':>11}   (µs)")
    for captura in a.capturas:
        filas = leer(captura, a.desde)
        cpu = sorted(f[2] for f in filas)
        print(f"{os.path.basename(os.path.normpath(captura)):<26}{len(filas):>10}{sum(cpu) / len(cpu):>11.1f}"
              f"{percentil(cpu, .5):>9.1f}{percentil(cpu, .99):>8.0f}{percentil(cpu, .999):>8.0f}{cpu[-1]:>9.0f}"
              f"{sum(1 for f in filas if f[1] > 1000):>7}{sum(1 for f in filas if f[3] > 0):>7}"
              f"{max(f[1] for f in filas):>11.0f}")
        m = memoria(captura, a.desde)
        if m:
            print(f"    memoria residente: {m[1]:.0f} MB al final; crece {m[0]:.1f} kB por segundo de señal"
                  f" ({m[0] * 3600 / 1024:.0f} MB por hora), medido en los últimos {m[2]:.0f} s")
        if a.periodo:
            fases = {}
            for marca, ocupado, c, _ in filas:
                # La medida de la lectura que empieza en «marca» es el proceso de la subtrama anterior.
                fases.setdefault((marca // TTI - 1) % a.periodo, []).append((ocupado, c))
            peor, v = max(fases.items(), key=lambda kv: percentil(sorted(x[0] for x in kv[1]), .5))
            print(f"    peor fase módulo {a.periodo}: subtrama {peor}, mediana de ocupación "
                  f"{percentil(sorted(x[0] for x in v), .5):.0f} µs (CPU {percentil(sorted(x[1] for x in v), .5):.0f} µs)"
                  f" en {len(v)} apariciones")
    return 0


if __name__ == "__main__":
    sys.exit(main())
