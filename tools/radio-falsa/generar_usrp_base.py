#!/usr/bin/env python3
"""Genera una clase base que implementa todos los métodos de uhd::usrp::multi_usrp lanzando «no simulado».

Uso: generar_usrp_base.py /usr/local/include/uhd/usrp/multi_usrp.hpp > usrp_base.hpp
multi_usrp es abstracta y tiene unos 150 métodos; x300_simulado.cpp solo redefine los que usa el controlador. Si el
controlador empieza a usar otro, la prueba falla diciendo cuál.
"""
import re
import sys


def main():
    texto = open(sys.argv[1], encoding="utf-8").read()
    texto = re.sub(r"/\*.*?\*/", "", texto, flags=re.S)
    texto = re.sub(r"//[^\n]*", "", texto)
    print("// Generado por generar_usrp_base.py; no editar.\n#pragma once\n#include <stdexcept>\n#include <uhd/usrp/multi_usrp.hpp>")
    print("namespace uhd { namespace usrp {\nstruct usrp_base : multi_usrp {")
    n = 0
    for firma in re.findall(r"virtual\s+([^;{}]*?)\s*=\s*0\s*;", texto, flags=re.S):
        firma = " ".join(firma.split())
        if "~" in firma:
            continue
        firma = re.sub(r"\s*=\s*[^,()]+(\([^()]*\))?(?=\s*[,)])", "", firma)      # sin valores por defecto
        nombre = re.search(r"(\w+)\s*\(", firma).group(1)
        print(f'  {firma} override {{ throw std::runtime_error("X300 simulado: {nombre} no está simulado"); }}')
        n += 1
    print("};\n}}\nusing uhd::usrp::usrp_base;")
    if n < 100:
        raise SystemExit(f"solo {n} métodos: ¿cambió el formato de la cabecera?")


if __name__ == "__main__":
    main()
