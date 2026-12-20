#!/usr/bin/env python3
"""Quita de enb/ las funciones que nadie usa.   Uso: podar.py ENB VIVAS.json [--prueba]

Se conserva una función si el enlazador la mantiene o si su nombre aparece en código que se conserva (otra función,
una tabla, una macro o una función de cabecera). Lo demás se borra con su comentario. Es prudente a propósito: ante la
duda, se queda. No decide sobre el comportamiento: eso lo comprueban después el oráculo y las pruebas.
"""
import collections
import json
import os
import re
import sys

PALABRA = re.compile(r"[A-Za-z_]\w*")
RUIDO = re.compile(r"/\*.*?\*/|//[^\n]*|\"(?:\\.|[^\"\\\n])*\"|'(?:\\.|[^'\\\n])*'", re.S)


def limpio(texto):
    return RUIDO.sub(lambda m: "\n" * m[0].count("\n") or " ", texto)


def equilibrado(lineas):
    n = 0
    for l in lineas:
        d = re.match(r"\s*#\s*(if|ifdef|ifndef|endif|else|elif)\b", l)
        if d:
            if d[1].startswith("if"):
                n += 1
            elif d[1] == "endif":
                n -= 1
            if n < 0 or (n == 0 and d[1] in ("else", "elif")):
                return False
    return n == 0


def inicio_real(lineas, i):
    """Primera línea (índice) de la definición que ctags sitúa en i: sube por el tipo de retorno y su comentario."""
    while i > 0 and lineas[i - 1].strip() and not re.search(r"[;}]\s*(//.*|/\*.*\*/\s*)?$", lineas[i - 1]) \
            and not lineas[i - 1].lstrip().startswith("#") and not re.match(r"\s*[A-Z][A-Z0-9_]+\s*\(|.*\)\s*$", lineas[i - 1]) \
            and "*/" not in lineas[i - 1] and not lineas[i - 1].lstrip().startswith("//"):
        i -= 1
    j = i
    while j > 0 and (lineas[j - 1].lstrip().startswith("//") and "INCLUDE" not in lineas[j - 1]):
        j -= 1
    if j > 0 and lineas[j - 1].rstrip().endswith("*/"):
        k = j - 1
        while k > 0 and "/*" not in lineas[k]:
            k -= 1
        if "Licensed" not in "".join(lineas[k:j]) and "_BEGIN" not in lineas[k] and "_END" not in "".join(lineas[k:j]) and lineas[k].lstrip().startswith("/*"):
            j = k
    return j


def main():
    raiz, datos = sys.argv[1], json.load(open(sys.argv[2]))
    prueba = "--prueba" in sys.argv
    fuentes = set(datos["fuentes"])
    texto = {}
    for f in set(datos["funciones"]) | fuentes:
        ruta = os.path.join(raiz, f)
        if os.path.exists(ruta) and (f in fuentes or f.endswith(".h")):
            texto[f] = open(ruta, encoding="latin1", newline="").read().split("\n")
    for d, _, fs in os.walk(raiz):
        for x in fs:
            if x.endswith(".h"):
                f = os.path.relpath(os.path.join(d, x), raiz)
                texto.setdefault(f, open(os.path.join(d, x), encoding="latin1", newline="").read().split("\n"))

    nodos, donde = {}, collections.defaultdict(list)          # (archivo, nombre, ini, fin) y sus palabras
    libres = set()                                            # palabras fuera de funciones: tablas, macros
    for f, lineas in texto.items():
        lim = limpio("\n".join(lineas)).split("\n")
        ocupadas = [False] * (len(lineas) + 1)
        for nombre, a, b in datos["funciones"].get(f, []):
            a -= 1
            if b > len(lineas):
                continue
            for i in range(a, b):
                ocupadas[i] = True
            n = (f, nombre, a, b)
            if re.fullmatch(r"[A-Z][A-Z0-9_]+", nombre):          # RB_GENERATE(...) y similares: no son funciones
                for i in range(a, b):
                    ocupadas[i] = False
                continue
            # en las cabeceras, las funciones se conservan siempre (static inline, macros de árbol...)
            cuerpo = " ".join(lim[a:b])
            nodos[n] = set(PALABRA.findall(cuerpo[cuerpo.find("{"):]))
            donde[nombre].append(n)
        resto = "\n".join("" if o else l for l, o in zip(lim, ocupadas))
        if f.endswith(".h"):
            for m in re.finditer(r"^\s*#\s*define\s+\w+((?:.*\\\r?\n)*.*)$", resto, re.M):
                libres |= set(PALABRA.findall(m[1]))
            resto = re.sub(r"^\s*#.*$", "", resto, flags=re.M)
        # lo que no es un prototipo: se queda con las sentencias que tienen «=» o llaves
        for s in re.split(r";", re.sub(r"^\s*#\s*(?!define).*$", "", resto, flags=re.M)):
            # un prototipo empieza en la primera columna; lo sangrado es el cuerpo de una función que ctags no entendió
            primera = next((l for l in s.split("\n") if l.strip()), "")
            if "=" in s or "{" in s or "define" in s or not re.match(r"[A-Za-z_]", primera):
                libres |= set(PALABRA.findall(s))

    # trozo de archivo que habría que borrar para quitar cada función; None si corta una directiva #if por la mitad
    trozo = {}
    for n in nodos:
        if n[0] not in fuentes or n[0] not in texto:
            continue
        lineas = texto[n[0]]
        a, b = inicio_real(lineas, n[2]), n[3]
        if not equilibrado(lineas[a:b]):
            a = n[2]
            while not equilibrado(lineas[a:b]) and a > max(0, n[2] - 12):
                a -= 1
        trozo[n] = (a, b) if equilibrado(lineas[a:b]) else None

    cola = []
    for n in nodos:
        f, nombre = n[0], n[1]
        if trozo.get(n) is None or f.endswith(".h") or nombre in datos["vivas"].get(f, []) or nombre in libres or nombre == "main":
            cola.append(n)
    queda = set(cola)
    while cola:
        for p in nodos[cola.pop()]:
            for n in donde.get(p, ()):
                if n not in queda:
                    queda.add(n)
                    cola.append(n)

    total = lineas_fuera = 0
    for f in sorted(fuentes):
        if f not in texto or f.startswith("tests/"):
            continue
        lineas = texto[f]
        fuera = [trozo[n] for n in nodos if n[0] == f and n not in queda]
        if not fuera:
            continue
        borrar = [False] * len(lineas)
        for a, b in fuera:
            for i in range(a, b):
                borrar[i] = True
        nuevas = [l for l, x in zip(lineas, borrar) if not x]
        t = re.sub(r"(\r?\n[ \t]*){4,}", "\n\n" if "\r" not in lineas[0] else "\r\n\r\n", "\n".join(nuevas))
        total += len(fuera)
        lineas_fuera += len(lineas) - t.count("\n") - 1
        if not prueba:
            open(os.path.join(raiz, f), "w", encoding="latin1", newline="").write(t)
    print(f"fuera {total} funciones y {lineas_fuera} líneas; quedan {len([n for n in queda if n[0] in fuentes])} funciones")


if __name__ == "__main__":
    main()
