#!/usr/bin/env python3
"""Resume banco.csv del banco de subida: porcentaje de bloques perdidos por escenario, receptor y SNR.

Uso: banco_subida.py SALIDA [SALIDA...]
«10 %» es la SNR interpolada a la que se pierde el 10 % de los bloques (— si no se alcanza en el barrido).
"""
import collections
import csv
import os
import sys


def umbral(curva, objetivo=10.0):
    puntos = sorted(curva.items())
    for (s0, p0), (s1, p1) in zip(puntos, puntos[1:]):
        if p0 >= objetivo > p1:
            return s0 + (p0 - objetivo) / (p0 - p1) * (s1 - s0)
    return None


def main():
    curvas, falsos, us, peor = collections.defaultdict(dict), collections.Counter(), collections.defaultdict(list), collections.Counter()
    for d in sys.argv[1:] or [sys.exit(__doc__)]:
        with open(os.path.join(d, "banco.csv"), encoding="utf-8") as f:
            for r in csv.DictReader(f):
                k = (r["escenario"], r["receptor"])
                curvas[k][float(r["snr_db"])] = 100 * int(r["fallos"]) / int(r["bloques"])
                falsos[k] += int(r["falsos"])
                us[k].append(float(r["us_por_subtrama"]))
                peor[k] = max(peor[k], float(r["us_peor"]))
    print(f"{'escenario':17}{'receptor':10}{'10 %':>8}{'falsos':>8}{'µs/sf':>7}{'µs peor':>9}   bloques perdidos (%) por SNR en dB")
    for (e, r), c in sorted(curvas.items()):
        u = umbral(c)
        print(f"{e:17}{r:10}{'—' if u is None else f'{u:+.1f} dB':>8}{falsos[e, r]:>8}{sum(us[e, r]) / len(us[e, r]):>7.0f}{peor[e, r]:>9.0f}   "
              + " ".join(f"{s:+.0f}:{p:.0f}" for s, p in sorted(c.items())))


if __name__ == "__main__":
    main()
