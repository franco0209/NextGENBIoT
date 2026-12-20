#!/usr/bin/env python3
"""Quita de l2_init() las entradas de mac_xface que ningún código enlazado lee.  Uso: podar_tabla.py ENB VIVAS.json

mac_xface es la tabla de punteros entre PHY y MAC de OAI. Una entrada sin lectores entre las funciones que conserva el
enlazador no puede llamarse nunca, así que asignarla solo sirve para arrastrar código.
"""
import json
import re
import sys

raiz, d = sys.argv[1], json.load(open(sys.argv[2]))
lectores = set()
for f in d["fuentes"]:
    try:
        lineas = open(f"{raiz}/{f}", encoding="latin1").read().split("\n")
    except OSError:
        continue
    dentro = [False] * (len(lineas) + 1)
    for nombre, a, b in d["funciones"].get(f, []):
        viva = nombre in d["vivas"].get(f, [])
        for i in range(a - 1, min(b, len(lineas))):
            dentro[i] = not viva                 # las funciones que no se enlazan no cuentan
    texto = "\n".join("" if x else l for l, x in zip(lineas, dentro))
    texto = re.sub(r"/\*.*?\*/|//[^\n]*", "", texto, flags=re.S)
    lectores |= set(re.findall(r"mac_xface->(\w+)\b(?!\s*=[^=])", texto))
ruta = f"{raiz}/openair2/LAYER2/MAC/main.c"
s = open(ruta, encoding="latin1", newline="").read()
fuera = []


def quitar(m):
    if m[1] in lectores:
        return m[0]
    fuera.append(m[1])
    return ""


s = re.sub(r"^[ \t]*mac_xface->(\w+)\s*=[^=;][^;]*;[^\n]*\n", quitar, s, flags=re.M)
open(ruta, "w", encoding="latin1", newline="").write(s)
print(len(fuera), "entradas fuera:", " ".join(fuera))
