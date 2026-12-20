#!/usr/bin/env python3
"""Dentro de la imagen de poda: qué archivos de enb/ no abre ninguna unidad de la compilación actual.

Uso: cabeceras.py DIRECTORIO_DE_COMPILACION FUENTES     (escribe una ruta relativa por línea)
Se apoya en los .d que deja el compilador, solo los de compile_commands.json: los de objetos viejos no cuentan.
"""
import json
import os
import re
import sys

build, oai = sys.argv[1:3]
usados, faltan = set(), 0
for c in json.load(open(os.path.join(build, "compile_commands.json"))):
    salida = c.get("output") or re.search(r" -o (\S+)", c["command"])[1]
    d = os.path.join(c["directory"], salida) + ".d"
    if not os.path.exists(d):
        faltan += 1
        print("sin dependencias:", c["file"], file=sys.stderr)
        continue
    for p in re.split(r"[\s\\]+", open(d).read()):
        if p and not p.endswith(":"):
            usados.add(os.path.realpath(os.path.join(c["directory"], p)))
for d, _, fs in os.walk(oai):
    if "/lte_build_oai" in d:
        continue
    for f in fs:
        if f.endswith((".h", ".c", ".cpp", ".hpp", ".cc", ".inc", ".def")) and os.path.realpath(os.path.join(d, f)) not in usados:
            print(os.path.relpath(os.path.join(d, f), oai))
