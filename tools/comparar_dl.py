#!/usr/bin/env python3
"""Compara dos capturas de la radio falsa (tools/radio-falsa/captura.c): oráculo DL de docs/plan.md.

Uso: comparar_dl.py REFERENCIA NUEVA [--desde MARCA] [--minimo N] [--iq]

REFERENCIA y NUEVA son directorios con huellas.txt (y, con --iq, iq.raw e iq.idx).
Compara las huellas de los bloques transmitidos con la misma marca de tiempo. Sale con 0 solo si
hay al menos N bloques en común (por defecto 1000), todos iguales, y ningún bloque con la misma
marca tiene distinto número de muestras. Sale con 3 si la referencia es trivial (casi sin variación o casi
toda ceros): dos capturas vacías no demuestran nada. Con --iq, si hay diferencias, mide además cuánto difieren
las IQ de la ventana guardada (diferencia máxima y EVM relativo a la referencia).
"""
import argparse
import functools
import os
import sys


@functools.lru_cache(maxsize=None)
def huella_ceros(muestras):
    """FNV-1a de 64 bits de un bloque de ceros, igual que tools/radio-falsa/captura.c."""
    h = 0xcbf29ce484222325
    for _ in range(muestras * 4):
        h = (h * 0x100000001b3) & 0xFFFFFFFFFFFFFFFF  # h ^= 0 no cambia nada
    return f"{h:016x}"


def leer_huellas(directorio, desde):
    bloques = {}
    ruta = os.path.join(directorio, "huellas.txt")
    with open(ruta, encoding="ascii") as f:
        for numero, linea in enumerate(f, 1):
            partes = linea.split()
            if len(partes) != 3:
                raise SystemExit(f"{ruta}:{numero}: línea mal formada: {linea.strip()!r}")
            marca, muestras, huella = int(partes[0]), int(partes[1]), partes[2]
            if marca < desde:
                continue
            if marca in bloques and bloques[marca] != (muestras, huella):
                raise SystemExit(f"{ruta}:{numero}: la marca {marca} aparece dos veces con contenido distinto")
            bloques[marca] = (muestras, huella)
    return bloques


def leer_iq(directorio):
    import numpy as np

    idx = os.path.join(directorio, "iq.idx")
    raw = os.path.join(directorio, "iq.raw")
    if not (os.path.exists(idx) and os.path.exists(raw)):
        return {}
    datos = np.fromfile(raw, dtype="<i2")
    tramos, posicion = {}, 0
    with open(idx, encoding="ascii") as f:
        for linea in f:
            marca, n = (int(x) for x in linea.split())
            tramo = datos[posicion:posicion + 2 * n].astype(np.float64)
            tramos[marca] = tramo[0::2] + 1j * tramo[1::2]
            posicion += 2 * n
    if posicion != len(datos):
        raise SystemExit(f"{raw}: el índice describe {posicion} valores y el archivo tiene {len(datos)}")
    return tramos


def comparar_iq(ref_dir, nueva_dir, distintas):
    import numpy as np

    ref, nueva = leer_iq(ref_dir), leer_iq(nueva_dir)
    comunes = sorted(m for m in distintas if m in ref and m in nueva and len(ref[m]) == len(nueva[m]))
    if not comunes:
        print("IQ: ninguna de las marcas distintas está en las dos ventanas guardadas")
        return
    peor_max, potencia_ref, potencia_err = 0.0, 0.0, 0.0
    for m in comunes:
        diferencia = nueva[m] - ref[m]
        peor_max = max(peor_max, float(np.max(np.abs(diferencia))))
        potencia_ref += float(np.sum(np.abs(ref[m]) ** 2))
        potencia_err += float(np.sum(np.abs(diferencia) ** 2))
    evm = 10 * np.log10(potencia_err / potencia_ref) if potencia_ref > 0 and potencia_err > 0 else float("-inf")
    print(f"IQ: {len(comunes)} bloques distintos medidos; diferencia máxima {peor_max:.0f} LSB; EVM {evm:.1f} dB")


def main():
    p = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    p.add_argument("referencia")
    p.add_argument("nueva")
    p.add_argument("--desde", type=int, default=0, help="ignorar bloques con marca menor (arranque)")
    p.add_argument("--minimo", type=int, default=1000, help="bloques en común exigidos")
    p.add_argument("--iq", action="store_true", help="medir la diferencia de IQ si hay bloques distintos")
    p.add_argument("--min-distintas", type=int, default=20,
                   help="huellas distintas exigidas en la referencia: menos indica una emisión trivial")
    p.add_argument("--min-no-nulos", type=float, default=0.10,
                   help="fracción mínima de bloques de la referencia que no son solo ceros")
    a = p.parse_args()

    ref = leer_huellas(a.referencia, a.desde)
    nueva = leer_huellas(a.nueva, a.desde)
    comunes = sorted(set(ref) & set(nueva))
    largo_distinto = [m for m in comunes if ref[m][0] != nueva[m][0]]
    distintas = [m for m in comunes if ref[m] != nueva[m]]
    iguales = len(comunes) - len(distintas)

    huellas_ref = {ref[m] for m in comunes}
    no_nulos = sum(1 for m in comunes if ref[m][1] != huella_ceros(ref[m][0]))
    print(f"referencia: {len(ref)} bloques · nueva: {len(nueva)} bloques · en común: {len(comunes)}")
    print(f"referencia en común: {len(huellas_ref)} huellas distintas · {no_nulos} bloques no nulos")
    print(f"iguales: {iguales} · distintos: {len(distintas)} · con distinto número de muestras: {len(largo_distinto)}")
    for m in distintas[:5]:
        print(f"  primera(s) diferencia(s): marca {m}: referencia {ref[m]} · nueva {nueva[m]}")
    if distintas and a.iq:
        comparar_iq(a.referencia, a.nueva, distintas)

    if len(comunes) < a.minimo:
        print(f"RESULTADO: INSUFICIENTE (menos de {a.minimo} bloques en común)")
        return 2
    if len(huellas_ref) < a.min_distintas or no_nulos < a.min_no_nulos * len(comunes):
        print("RESULTADO: TRIVIAL (la referencia casi no varía o es casi toda ceros: el eNB no emitió de verdad)")
        return 3
    if distintas:
        print("RESULTADO: DISTINTO")
        return 1
    print("RESULTADO: IDÉNTICO bit a bit")
    return 0


if __name__ == "__main__":
    sys.exit(main())
