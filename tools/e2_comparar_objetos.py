#!/usr/bin/env python3
"""Compara objeto por objeto dos construcciones del eNB (salida de tools/hashes_objetos.py).

Uso: e2_comparar_objetos.py BASE.tsv NUEVA.tsv [--objetivos lte-softmodem,PHY,...]

Empareja por ruta de la fuente. Informa: objetos iguales, distintos, solo en una de las dos y faltantes.
Sale con 0 solo si todas las fuentes de BASE están en NUEVA con la misma huella (sin depuración).
"""
import argparse
import collections
import sys


def leer(ruta, objetivos):
    d = {}
    for linea in open(ruta):
        fuente, objetivo, huella = linea.rstrip("\n").split("\t")
        if objetivos and objetivo not in objetivos:
            continue
        d[fuente] = (objetivo, huella)
    return d


def main():
    p = argparse.ArgumentParser()
    p.add_argument("base")
    p.add_argument("nueva")
    p.add_argument("--objetivos", default="")
    a = p.parse_args()
    objetivos = set(x for x in a.objetivos.split(",") if x)
    base, nueva = leer(a.base, objetivos), leer(a.nueva, objetivos)
    comunes = sorted(set(base) & set(nueva))
    distintos = [f for f in comunes if base[f][1] != nueva[f][1]]
    faltan = [f for f in comunes if "FALTA" in (base[f][1], nueva[f][1])]
    solo_base = sorted(set(base) - set(nueva))
    solo_nueva = sorted(set(nueva) - set(base))
    por_obj = collections.Counter(base[f][0] for f in comunes)
    print("base: %d objetos · nueva: %d · en común: %d" % (len(base), len(nueva), len(comunes)))
    print("iguales: %d · distintos: %d · faltan: %d · solo en base: %d · solo en nueva: %d"
          % (len(comunes) - len(distintos), len(distintos), len(faltan), len(solo_base), len(solo_nueva)))
    print("por biblioteca:", ", ".join("%s %d" % kv for kv in sorted(por_obj.items())))
    for etiqueta, lista in (("distinto", distintos), ("solo en base", solo_base), ("solo en nueva", solo_nueva)):
        for f in lista[:15]:
            print("  %s: %s" % (etiqueta, f))
        if len(lista) > 15:
            print("  … y %d más" % (len(lista) - 15))
    ok = not distintos and not solo_base and not faltan
    print("RESULTADO:", "IDÉNTICOS objeto por objeto" if ok else "HAY DIFERENCIAS")
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
