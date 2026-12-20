#!/usr/bin/env python3
"""E2 de nextGeNBIot: poda enb/ a lo que necesita el eNB NB-IoT.

Uso: e2_podar.py USADOS.txt ARBOL [--aplicar]

Conserva:
  - los archivos de USADOS.txt (fuentes y cabeceras que compila lte-softmodem, según depend.make);
  - las entradas de la construcción que depend.make no ve (CONSERVAR, abajo): gramáticas ASN.1, scripts de
    generación y sus parches, el generador S1AP;
  - las pruebas (tests/), la licencia y el CMake nuevo.
Sin --aplicar solo informa. Con --aplicar borra el resto y los directorios que queden vacíos.
"""
import os
import sys

CONSERVAR = [
    "CMakeLists.txt",                       # construcción nueva (E2)
    "LICENSE", "NOTICE.txt", "README_NARROWCAST.md",
    "openair2/RRC/LITE/MESSAGES/asn1c/ASN1_files/RRC-e30.asn",
    "openair3/S1AP/MESSAGES/ASN1/asn1tostruct.py",
    "openair3/S1AP/MESSAGES/ASN1/R10.5/",
    "cmake_targets/tools/generate_asn1",
    "cmake_targets/tools/fix_asn1",
    "cmake_targets/tools/fix_asn1.data/RRC.rel14/",
    "common/utils/itti/intertask_interface_types.h",
    "tests/",
]


def conservar(rel, usados):
    if rel in usados:
        return True
    return any(rel == c or (c.endswith("/") and rel.startswith(c)) for c in CONSERVAR)


def main():
    usados_txt, arbol = sys.argv[1], sys.argv[2]
    aplicar = "--aplicar" in sys.argv[3:]
    usados = set(open(usados_txt).read().split())
    faltan = sorted(u for u in usados if not os.path.exists(os.path.join(arbol, u)))
    if faltan:
        sys.exit("archivos usados que no están en el árbol: %s" % faltan[:10])
    quedan = borrar = 0
    tam_q = tam_b = 0
    por_dir = {}
    for raiz, _, nombres in os.walk(arbol):
        for n in nombres:
            ruta = os.path.join(raiz, n)
            rel = os.path.relpath(ruta, arbol)
            t = os.path.getsize(ruta)
            if conservar(rel, usados):
                quedan += 1
                tam_q += t
            else:
                borrar += 1
                tam_b += t
                clave = "/".join(rel.split("/")[:2])
                por_dir[clave] = por_dir.get(clave, 0) + 1
                if aplicar:
                    os.remove(ruta)
    if aplicar:
        for raiz, dirs, nombres in os.walk(arbol, topdown=False):
            if raiz != arbol and not os.listdir(raiz):
                os.rmdir(raiz)
    print("se conservan %d archivos (%.1f MB) · se %s %d (%.1f MB)"
          % (quedan, tam_q / 1e6, "borraron" if aplicar else "borrarían", borrar, tam_b / 1e6))
    for k, v in sorted(por_dir.items(), key=lambda kv: -kv[1])[:20]:
        print("  %5d  %s" % (v, k))


if __name__ == "__main__":
    main()
