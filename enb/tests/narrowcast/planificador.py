"""Qué emite la bajada en cada subtrama según las órdenes del MAC (planificador.c), contra planificador_huellas.txt.

Ejecutar desde el directorio de compilación del eNB. --grabar escribe las huellas. Cada celda va en un proceso y se
ejecutan a la vez; tarda alrededor de un minuto.

Diferencia admitida: O17 (docs/correcciones.md). OAI no codificaba el SIB1 cuando su primera trama no es la 0 ni la 1
(4 repeticiones con PCI mod 4 != 0, 8 repeticiones con PCI impar): en esas celdas, y en la siguiente del mismo proceso,
la huella del SIB1 tiene que cambiar. La del resto, nunca.

Las órdenes evitan lo que OAI hacía mal: O16 y O18, que se comprueban en nb/pruebas/transmisor.cpp, y O20, que se comprueba
aquí aparte, sin huellas. Para volver
a grabar las huellas hay que usar un árbol con la máquina de estados de OAI (4da5b9e es el último), nunca el actual.
"""
from pathlib import Path
import argparse
import json
import os
import shlex
import subprocess
import sys
import tempfile

aqui = Path(__file__).resolve().parent
huellas = aqui / "planificador_huellas.txt"
PCIS = [0, 1, 2, 3, 6, 251, 252, 503]
MODOS = [(0, 0), (0, 1), (1, 0), (1, 1), (2, 0), (3, 0)]   # (modo de operación, CRS de LTE)

parser = argparse.ArgumentParser()
parser.add_argument("--grabar", action="store_true")
args = parser.parse_args()


def o17_solo(pci, info):
    rep = (4, 8, 16)[info % 3]
    return (rep == 4 and pci % 4 != 0) or (rep == 8 and pci % 2 == 1)


def o17(pci, info):
    # También el schedulingInfoSIB1 siguiente: hasta su primera codificación se manda el SIB1 que quedaba, que con OAI
    # era el de antes del anterior y ahora es el del anterior
    return o17_solo(pci, info) or (info > 0 and o17_solo(pci, info - 1))


with tempfile.TemporaryDirectory() as tmp:
    tmp = Path(os.environ.get("PLANIFICADOR_TMP", tmp))   # conservar el ejecutable para depurar
    tmp.mkdir(parents=True, exist_ok=True)
    exe = tmp / "planificador"
    commands = json.loads(Path("compile_commands.json").read_text())
    flags = next(shlex.split(c["command"]) for c in commands if c["file"].endswith("/phy_procedures_lte_eNb_NB_IoT.c"))
    includes = [a for a in flags if a.startswith(("-I", "-D", "-m"))]
    obj = tmp / "planificador.o"
    subprocess.run(["gcc", "-std=gnu99", "-O2", "-fcommon", "-Wall", "-Wno-packed-bitfield-compat", *includes, "-c",
                    str(aqui / "planificador.c"), "-o", str(obj)], check=True)
    link = shlex.split(Path("CMakeFiles/lte-softmodem.dir/link.txt").read_text())
    link = [a for a in link if not a.startswith("-Wl,-Map=")]
    link[link.index("-o") + 1] = str(exe)
    subprocess.run(link[:1] + ["-Wl,--wrap=main", str(obj)] + link[1:] + ["-lstdc++"], check=True)
    if not args.grabar:
        for celda in ((0, 3, 0, 1), (251, 0, 1, 1)):
            r = subprocess.run([str(exe), *map(str, celda), "o20"], capture_output=True, text=True)
            print(r.stdout, end="")
            if r.returncode or r.stdout.count("bien") != 2:
                fallos_o20 = [l for l in r.stderr.splitlines() if l.startswith("caída")]
                sys.exit(f"planificador FAIL: O20 en la celda {celda}: sale con {r.returncode} {' '.join(fallos_o20)}")
    celdas = [(pci, m, c, r) for pci in PCIS for m, c in MODOS for r in (0, 1)]
    procesos, lineas, fallos = [], [], []
    for celda in celdas:
        while sum(p.poll() is None for _, p in procesos) >= (os.cpu_count() or 1):
            procesos[[p.poll() is None for _, p in procesos].index(True)][1].wait()
        procesos.append((celda, subprocess.Popen([str(exe), *map(str, celda)], stdout=subprocess.PIPE,
                                                 stderr=subprocess.DEVNULL, text=True)))
    for celda, p in procesos:
        out, _ = p.communicate()
        lineas += [l for l in out.splitlines() if l.startswith("huella ")]
        if p.returncode or out.count("huella ") != 12:
            fallos.append((celda, p.returncode, out.count("huella ")))
if fallos:
    sys.exit(f"planificador FAIL: terminaron mal {fallos}")
lineas.sort(key=lambda l: tuple(int(x) for x in l.split()[1:6]))
if args.grabar:
    huellas.write_text("# Bajada por subtrama según las órdenes del MAC (planificador.c): PCI, modo, CRS, rel13_5,\n"
                       "# schedulingInfoSIB1, huella de las subtramas de SIB1 y del resto. Grabadas con la máquina de\n"
                       "# estados de OAI (SIB_NB_IoT.c, árbol 4da5b9e), sin las órdenes de O16, O18 y O20.\n" + "\n".join(lineas) + "\n", encoding="utf-8")
    print(f"Grabadas {len(lineas)} huellas en {huellas.name}")
    sys.exit(0)
esperadas = {tuple(l.split()[1:6]): l.split()[6:] for l in huellas.read_text(encoding="utf-8").splitlines()
             if l.startswith("huella ")}
mal = cambiadas = 0
for l in lineas:
    clave, (sib1, resto) = tuple(l.split()[1:6]), l.split()[6:]
    e_sib1, e_resto = esperadas[clave]
    pci, info = int(clave[0]), int(clave[4])
    if resto != e_resto or (sib1 != e_sib1) != o17(pci, info):
        mal += 1
        if mal <= int(os.environ.get("PLANIFICADOR_MAX", "10")):
            print("distinta", " ".join(clave), "SIB1" if sib1 != e_sib1 else "", "resto" if resto != e_resto else "")
    cambiadas += sib1 != e_sib1
if mal or len(lineas) != len(esperadas):
    sys.exit(f"planificador FAIL: {mal} celdas distintas de {len(lineas)}")
print(f"planificador PASS: {len(lineas)} celdas iguales a OAI ({cambiadas} con el SIB1 corregido, O17)")
