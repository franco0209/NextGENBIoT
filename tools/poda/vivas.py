#!/usr/bin/env python3
"""Dentro de la imagen de poda: qué funciones de cada fuente conserva el enlazador (--gc-sections), más ctags.

Uso: vivas.py DIRECTORIO_DE_COMPILACION FUENTES SALIDA.json     (lo llama tools/poda/podar.sh)
"""
import collections
import json
import os
import re
import subprocess
import sys


def main():
    build, oai, salida = sys.argv[1:4]
    mapa = open(os.path.join(build, "mapa.txt"), errors="replace").read()
    mapa = mapa[mapa.index("Linker script and memory map"):]
    mapa = re.sub(r"\n\s{10,}(0x[0-9a-f]+\s+0x)", r" \1", mapa)
    comandos = [c for c in json.load(open(os.path.join(build, "compile_commands.json"))) if c["file"].startswith(oai + "/")]
    fuentes = {os.path.realpath(c["file"])[len(oai) + 1:] for c in comandos}
    fuentes = {f for f in fuentes if not f.startswith("cmake_targets/lte_build_oai")}
    por_base = collections.defaultdict(list)
    for f in fuentes:
        por_base[os.path.basename(f)].append(f)
    vivas = collections.defaultdict(set)      # fuente -> nombres de sección vivos (funciones y datos)
    for m in re.finditer(r"^ \.(text|data|rodata|bss|data\.rel\.ro|data\.rel)\.([\w.$]+)\s+(0x[0-9a-f]+)\s+(0x[0-9a-f]+)\s+(\S.*)$", mapa, re.M):
        if int(m[3], 16) == 0 or int(m[4], 16) == 0:
            continue
        o = m[5]
        a = re.search(r"\(([^)]+)\.o\)$", o) or re.search(r"([^/]+)\.o$", o)
        nombre = re.sub(r"^(unlikely|hot|startup|exit|local)\.", "", m[2])
        nombre = re.sub(r"\.(isra|part|constprop|cold|lto_priv|\d+).*$", "", nombre)
        for f in por_base.get(a[1], []):
            vivas[f].add(nombre)
    funciones = collections.defaultdict(list)
    todas = subprocess.run(["find", oai, "(", "-name", "*.c", "-o", "-name", "*.h", ")", "-not", "-path", "*/lte_build_oai/*"],
                           capture_output=True, text=True).stdout.split()
    r = subprocess.run(["ctags", "--output-format=json", "--languages=C", "--langmap=C:.c.h", "--kinds-C=f", "--fields=+ne", "-L", "-"],
                       input="\n".join(todas), capture_output=True, text=True, errors="replace")
    for linea in r.stdout.splitlines():
        t = json.loads(linea)
        if "end" in t:
            funciones[t["path"][len(oai) + 1:]].append([t["name"], t["line"], t["end"]])
    json.dump({"fuentes": sorted(fuentes), "vivas": {f: sorted(v) for f, v in vivas.items()}, "funciones": funciones}, open(salida, "w"))
    print(len(fuentes), "fuentes;", sum(len(v) for f, v in funciones.items() if f in fuentes), "funciones;",
          sum(len(vivas[f] & {x[0] for x in funciones[f]}) for f in fuentes), "vivas")


if __name__ == "__main__":
    main()
