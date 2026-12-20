#!/usr/bin/env python3
"""Huella de cada objeto compilado, sin la información de depuración (para comparar dos construcciones).

Uso, dentro del contenedor: hashes_objetos.py DIR_BUILD [objetivo ...] > hashes.tsv
Lee DIR_BUILD/compile_commands.json y, para cada fuente de los objetivos pedidos (por defecto todos), escribe
"<fuente>\\t<objetivo>\\t<sha256 del objeto tras objcopy --strip-debug>". Se comparan con tools/e2_comparar_objetos.py.
La información de depuración se quita porque guarda la línea de compilación completa y rutas del directorio de
compilación, que cambian aunque el código máquina sea el mismo. Compatible con Python 3.5.
"""
import hashlib
import json
import os
import shlex
import subprocess
import sys
import tempfile


def main():
    build = sys.argv[1]
    pedidos = set(sys.argv[2:])
    cc = json.load(open(os.path.join(build, "compile_commands.json")))
    tmp = tempfile.mkdtemp()
    salida = os.path.join(tmp, "obj.o")
    for c in sorted(cc, key=lambda x: x["file"]):
        w = shlex.split(c["command"])
        objeto = w[w.index("-o") + 1]
        if "CMakeFiles/" not in objeto:
            continue
        objetivo = objeto.split("CMakeFiles/", 1)[1].split(".dir/", 1)[0]
        if pedidos and objetivo not in pedidos:
            continue
        ruta = objeto if os.path.isabs(objeto) else os.path.join(c["directory"], objeto)
        if not os.path.exists(ruta):
            print("%s\t%s\tFALTA" % (c["file"], objetivo))
            continue
        subprocess.check_call(["objcopy", "--strip-debug", ruta, salida])
        with open(salida, "rb") as f:
            print("%s\t%s\t%s" % (c["file"], objetivo, hashlib.sha256(f.read()).hexdigest()))


if __name__ == "__main__":
    main()
