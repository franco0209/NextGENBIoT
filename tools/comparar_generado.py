#!/usr/bin/env python3
"""Compara el código que generan dos versiones de asn1tostruct.py (Python 2 de OAI y el port a Python 3).

Uso: comparar_generado.py DIR_A DIR_B

Ignora la cabecera con la fecha, el usuario y la ruta de entrada. Para cada archivo dice:
  IDÉNTICO          mismo texto;
  MISMO CONTENIDO   los mismos bloques de nivel superior (funciones, estructuras) en otro orden. Pasa porque
                    Python 2 recorre los diccionarios en orden de hash y Python 3 en orden de inserción;
  DISTINTO          algún bloque cambia: se muestran los primeros.
Sale con 0 si ningún archivo es DISTINTO y los dos directorios tienen los mismos archivos.
"""
import collections
import os
import re
import sys

CABECERA = re.compile(r"^ \* (Created on: .*| \* from .*|from .*)$")


def normalizar(texto):
    lineas = [l for l in texto.splitlines() if not CABECERA.match(l)]
    return "\n".join(lineas) + "\n"


def bloques(texto):
    # Un bloque termina en una línea vacía seguida de texto en la columna 0.
    return [b.strip("\n") for b in re.split(r"\n[ \t]*\n(?=\S)", texto) if b.strip()]


def main():
    if len(sys.argv) != 3:
        print(__doc__)
        return 64
    a_dir, b_dir = sys.argv[1], sys.argv[2]
    a_arch, b_arch = sorted(os.listdir(a_dir)), sorted(os.listdir(b_dir))
    estado = 0
    if a_arch != b_arch:
        print("archivos distintos:", sorted(set(a_arch) ^ set(b_arch)))
        estado = 1
    for nombre in sorted(set(a_arch) & set(b_arch)):
        with open(os.path.join(a_dir, nombre), encoding="latin1") as f:
            a = normalizar(f.read())
        with open(os.path.join(b_dir, nombre), encoding="latin1") as f:
            b = normalizar(f.read())
        if a == b:
            print("%-20s IDÉNTICO" % nombre)
            continue
        ca, cb = collections.Counter(bloques(a)), collections.Counter(bloques(b))
        if ca == cb:
            print("%-20s MISMO CONTENIDO, otro orden (%d bloques)" % (nombre, sum(ca.values())))
            continue
        estado = 1
        solo_a, solo_b = list((ca - cb).elements()), list((cb - ca).elements())
        print("%-20s DISTINTO: %d bloques solo en A, %d solo en B" % (nombre, len(solo_a), len(solo_b)))
        for etiqueta, lista in (("A", solo_a), ("B", solo_b)):
            for blq in lista[:2]:
                print("  --- solo en %s:\n    %s" % (etiqueta, "\n    ".join(blq.splitlines()[:6])))
    return estado


if __name__ == "__main__":
    sys.exit(main())
