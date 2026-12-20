#!/usr/bin/env python3
"""Lista exacta de lo que compila el eNB de referencia (E1 → E2 de docs/plan.md).

Uso: lista_compilada.py DIR_BUILD ARBOL SALIDA [--objetivo lte-softmodem --objetivo oai_usrpdevif ...]

DIR_BUILD: copia de cmake_targets/lte_build_oai/build de la imagen de referencia, con compile_commands.json,
           CMakeFiles/*/link.txt, CMakeFiles/*/flags.make y CMakeFiles/*/depend.make.
ARBOL:     el árbol fuente local (enb/), para saber qué archivos sobran.
SALIDA:    directorio donde se escriben:
  usados.txt      archivos del árbol que entran en la compilación (fuentes y cabeceras), rutas relativas
  generados.txt   archivos generados en el directorio de compilación (ASN.1, etc.)
  definiciones.txt las macros -D y opciones de compilación de cada objetivo
  resumen.md      uso por directorio y directorios que no aporta nada a los objetivos

Se sigue el cierre de enlace de cada objetivo (las bibliotecas de link.txt) para no contar objetivos que
build_oai haya compilado de más.

OJO: usados.txt es un MÍNIMO. depend.make no ve las entradas de construcción (especificaciones ASN.1,
asn1tostruct.py, build_helper, módulos de CMake, pruebas). Podar solo por esta lista rompe la construcción.
"""
import argparse
import collections
import json
import os
import re
import shlex
import sys

RAIZ_IMAGEN = "/opt/oai"


def objetivos_del_cierre(build, iniciales):
    """Objetivos de CMake alcanzables desde los iniciales siguiendo las bibliotecas estáticas y módulos de link.txt."""
    dirs = {d[:-4]: os.path.join(build, "CMakeFiles", d)
            for d in os.listdir(os.path.join(build, "CMakeFiles")) if d.endswith(".dir")}
    pendientes, vistos = list(iniciales), set()
    while pendientes:
        t = pendientes.pop()
        if t in vistos:
            continue
        if t not in dirs:
            raise SystemExit(f"no existe CMakeFiles/{t}.dir en {build}")
        vistos.add(t)
        link = os.path.join(dirs[t], "link.txt")
        if not os.path.exists(link):
            continue
        with open(link) as f:
            texto = f.read()
        for lib in re.findall(r"lib([A-Za-z0-9_\-]+)\.(?:a|so)\b", texto):
            if lib in dirs and lib not in vistos:
                pendientes.append(lib)
    return {t: dirs[t] for t in vistos}


def dependencias(dir_objetivo, build):
    archivos = set()
    ruta = os.path.join(dir_objetivo, "depend.make")
    if not os.path.exists(ruta):
        return archivos
    with open(ruta) as f:
        for linea in f:
            linea = linea.strip()
            if not linea or linea.startswith("#") or ":" not in linea:
                continue
            dep = linea.split(":", 1)[1].strip()
            if not dep:
                continue
            if not os.path.isabs(dep):
                dep = os.path.normpath(os.path.join(RAIZ_IMAGEN, "cmake_targets/lte_build_oai/build", dep))
            archivos.add(dep)
    return archivos


def flags(dir_objetivo):
    ruta = os.path.join(dir_objetivo, "flags.make")
    resultado = {}
    if os.path.exists(ruta):
        with open(ruta) as f:
            for linea in f:
                m = re.match(r"(C_FLAGS|CXX_FLAGS|C_DEFINES|CXX_DEFINES)\s*=\s*(.*)", linea.strip())
                if m:
                    resultado[m.group(1)] = m.group(2)
    return resultado


def main():
    p = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    p.add_argument("build")
    p.add_argument("arbol")
    p.add_argument("salida")
    p.add_argument("--objetivo", action="append", default=None)
    a = p.parse_args()
    iniciales = a.objetivo or ["lte-softmodem", "oai_usrpdevif"]

    with open(os.path.join(a.build, "compile_commands.json")) as f:
        comandos = json.load(f)
    cierre = objetivos_del_cierre(a.build, iniciales)

    usados, generados = set(), set()
    prefijo_build = RAIZ_IMAGEN + "/cmake_targets/lte_build_oai/build/"
    for t, d in cierre.items():
        for dep in dependencias(d, a.build):
            if dep.startswith(prefijo_build):
                generados.add(dep[len(prefijo_build):])
            elif dep.startswith(RAIZ_IMAGEN + "/"):
                usados.add(dep[len(RAIZ_IMAGEN) + 1:])
    # Las fuentes de compile_commands de los objetivos del cierre (por si depend.make no las listara).
    for c in comandos:
        archivo = c["file"]
        objeto = None
        for palabra in shlex.split(c.get("command", "")):
            if palabra.endswith(".o") and "CMakeFiles/" in palabra:
                objeto = palabra
        if not objeto:
            continue
        objetivo = objeto.split("CMakeFiles/", 1)[1].split(".dir/", 1)[0]
        if objetivo in cierre and archivo.startswith(RAIZ_IMAGEN + "/"):
            if archivo.startswith(prefijo_build):
                generados.add(archivo[len(prefijo_build):])
            else:
                usados.add(archivo[len(RAIZ_IMAGEN) + 1:])
    if not usados:
        raise SystemExit("no se encontró ningún archivo usado: ¿faltan los depend.make?")

    os.makedirs(a.salida, exist_ok=True)
    with open(os.path.join(a.salida, "usados.txt"), "w") as f:
        f.write("\n".join(sorted(usados)) + "\n")
    with open(os.path.join(a.salida, "generados.txt"), "w") as f:
        f.write("\n".join(sorted(generados)) + "\n")
    with open(os.path.join(a.salida, "definiciones.txt"), "w") as f:
        for t in sorted(cierre):
            fl = flags(cierre[t])
            f.write(f"[{t}]\n")
            for k in sorted(fl):
                f.write(f"{k} = {fl[k]}\n")
            f.write("\n")

    # Resumen por directorio, contra el árbol local.
    total = collections.Counter()
    usado = collections.Counter()
    tam_total = collections.Counter()
    for raiz, _, nombres in os.walk(a.arbol):
        for n in nombres:
            ruta = os.path.relpath(os.path.join(raiz, n), a.arbol)
            clave = "/".join(ruta.split("/")[:2])
            total[clave] += 1
            tam_total[clave] += os.path.getsize(os.path.join(raiz, n))
            if ruta in usados:
                usado[clave] += 1
    faltan = sorted(u for u in usados if not os.path.exists(os.path.join(a.arbol, u)))
    with open(os.path.join(a.salida, "resumen.md"), "w") as f:
        f.write(f"# Lo que compila la referencia\n\nObjetivos: {', '.join(iniciales)}; cierre de enlace: "
                f"{', '.join(sorted(cierre))}.\n\n")
        f.write(f"Archivos del árbol usados: **{len(usados)}** de {sum(total.values())}. Generados: {len(generados)}.\n\n")
        f.write("**Es un mínimo:** faltan las entradas de construcción (ASN.1, asn1tostruct.py, build_helper, "
                "módulos de CMake, pruebas). No podar solo por esta lista.\n\n")
        if faltan:
            f.write(f"**Aviso:** {len(faltan)} archivos usados no existen en el árbol local: {', '.join(faltan[:10])}\n\n")
        f.write("| Directorio | Usados | Archivos | Tamaño |\n|---|---:|---:|---:|\n")
        for clave in sorted(total, key=lambda k: -tam_total[k]):
            f.write(f"| `{clave}` | {usado[clave]} | {total[clave]} | {tam_total[clave] / 1e6:.1f} MB |\n")
    print(f"usados: {len(usados)} · generados: {len(generados)} · objetivos: {len(cierre)} · salida en {a.salida}")
    return 1 if faltan else 0


if __name__ == "__main__":
    sys.exit(main())
