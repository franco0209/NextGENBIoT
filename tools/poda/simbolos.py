#!/usr/bin/env python3
"""Dentro de la imagen de poda: resuelve las directivas #if que esta compilación decide siempre igual.

Uso: simbolos.py DIRECTORIO_DE_COMPILACION FUENTES SALIDA      (escribe las opciones para unifdef, una por línea)
Define lo que CMake define igual para todas las unidades de C y da por no definido lo que aparece en un #if pero nadie
define: ni CMake, ni una cabecera del árbol, ni el compilador, ni las cabeceras del sistema que se incluyen.
"""
import json
import os
import re
import shlex
import subprocess
import sys


def main():
    build, oai, salida = sys.argv[1:4]
    conjuntos, ejemplo = [], None
    definibles = set()
    for c in json.load(open(os.path.join(build, "compile_commands.json"))):
        args = shlex.split(c["command"])
        d = {}
        for a in args:
            if a.startswith("-D"):
                k, _, v = a[2:].partition("=")
                d[k] = v or "1"
        definibles |= set(d)
        if c["file"].startswith(oai) and "/tests/" not in c["file"]:     # el núcleo nb/ no usa estas definiciones
            conjuntos.append(d)
        if c["file"].endswith("lte-softmodem.c"):
            ejemplo = (c["directory"], [a for a in args if a.startswith(("-D", "-I", "-m", "-std", "-f"))], c["file"])
    comun = dict(conjuntos[0])
    for d in conjuntos[1:]:
        comun = {k: v for k, v in comun.items() if d.get(k) == v}
    en_if, en_arbol = set(), set()
    for d, _, fs in os.walk(oai):
        if "/lte_build_oai" in d and not d.startswith(build):
            continue
        for f in fs:
            if f.endswith((".c", ".h", ".cpp", ".hpp")):
                t = open(os.path.join(d, f), encoding="latin1").read()
                t = re.sub(r"\\\r?\n", " ", t)
                for m in re.finditer(r"^[ \t]*#[ \t]*(?:if|elif|ifdef|ifndef)\b(.*)$", t, re.M):
                    en_if |= set(re.findall(r"[A-Za-z_]\w*", re.sub(r"/\*.*?\*/|//.*", "", m[1])))
                en_arbol |= set(re.findall(r"^[ \t]*#[ \t]*(?:define|undef)[ \t]+(\w+)", t, re.M))
    carpeta, args, archivo = ejemplo
    r = subprocess.run(["gcc", *args, "-dM", "-E", archivo], cwd=carpeta, capture_output=True, text=True)
    sistema = set(re.findall(r"^#define (\w+)", r.stdout, re.M))
    assert len(sistema) > 1000, r.stderr[-500:]
    no = {s for s in en_if if s not in definibles | en_arbol | sistema and s != "defined" and not s.startswith("__")}
    no |= {"__arm__", "__ARM_NEON__", "__aarch64__", "__i386__"} & en_if
    comun = {k: v for k, v in comun.items() if k in en_if and k not in en_arbol and re.fullmatch(r"-?\d+", v)}
    with open(salida, "w") as f:
        f.write("".join(f"-D{k}={v}\n" for k, v in sorted(comun.items())) + "-D__x86_64__=1\n" + "".join(f"-U{k}\n" for k in sorted(no)))
    print(len(comun), "definidos;", len(no), "sin definir")
    print("no se tocan (los define el árbol o dependen de la unidad):", " ".join(sorted((en_if & (en_arbol | definibles)) - set(comun) - {s for s in en_if if s.endswith(("_H", "_H_", "_H__", "_h"))}))[:1500])


if __name__ == "__main__":
    main()
