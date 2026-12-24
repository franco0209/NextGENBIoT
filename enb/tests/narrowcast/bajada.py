"""La bajada nueva (nb/phy/dl) frente a la de OAI, en todas las celdas (bajada.cpp).

Desde el directorio de compilación de un árbol que aún tenga la bajada de OAI (hasta e43af8e): compara bit a bit y
comprueba las huellas de bajada_huellas.txt (--grabar las escribe). En cualquier otro caso, o con --sin-oai: solo el
código nuevo, contra las huellas grabadas con OAI. Necesita g++ >= 10. Tarda unos segundos.
"""
from pathlib import Path
import argparse
import json
import os
import shlex
import subprocess
import sys
import tempfile
import time

aqui = Path(__file__).resolve().parent
enb = aqui.parents[1]
dl = enb.parent / "nb" / "phy" / "dl"
huellas = aqui / "bajada_huellas.txt"
# Las mismas opciones que nb_dl en enb/CMakeLists.txt: sin -ffast-math ni contracción, o cambia algún bit
GRUPOS = ["crs", "colocar", "mapear", "npbch", "nrs", "npdsch_aleatorizar", "dci", "npss", "nsss",
          "npdsch_codificar"]
OPCIONES_DL = ["-std=c++20", "-O2", "-ffp-contract=off", "-fPIC", "-Wall", "-Wextra", "-Werror"]

parser = argparse.ArgumentParser()
parser.add_argument("--grabar", action="store_true", help="escribir bajada_huellas.txt (solo comparando con OAI)")
parser.add_argument("--sin-oai", action="store_true")
args = parser.parse_args()

# La bajada de OAI salió del árbol después de grabar las huellas (bajada_oai.c solo compila con ella, hasta e43af8e)
fuente_tx = enb / "openair1/SCHED/phy_procedures_lte_eNb_NB_IoT.c"
texto_tx = fuente_tx.read_text(encoding="latin1") if fuente_tx.exists() else ""
con_oai = (not args.sin_oai and Path("CMakeFiles/lte-softmodem.dir/link.txt").exists()
           and "static void nbiot_inband_rotation" in texto_tx)
if args.grabar and not con_oai:
    sys.exit("--grabar necesita la bajada de OAI (ejecutar desde el directorio de compilación)")

with tempfile.TemporaryDirectory() as tmp:
    tmp = Path(os.environ.get("BAJADA_TMP", tmp))   # BAJADA_TMP: conservar los ejecutables para depurar
    tmp.mkdir(parents=True, exist_ok=True)
    exe = tmp / "bajada"
    dl_o = tmp / "nb_dl.o"
    # Desde la compilación del eNB, con las opciones con las que se enlaza en lte-softmodem
    opciones = OPCIONES_DL
    if Path("compile_commands.json").exists():
        for c in json.loads(Path("compile_commands.json").read_text()):
            if c["file"].endswith("/nb/phy/dl/nb_dl.cpp"):
                opciones = [a for a in shlex.split(c["command"])[1:] if a.startswith(("-std", "-O", "-f", "-m", "-W", "-D"))]
                print("opciones de nb_dl.cpp en el eNB:", " ".join(opciones))
    subprocess.run(["g++", *opciones, "-c", str(dl / "nb_dl.cpp"), "-o", str(dl_o)], check=True)
    prueba_o = tmp / "bajada.o"
    subprocess.run(["g++", "-std=c++20", "-O2", "-Wall", "-Wextra", "-Werror", "-I", str(dl),
                    *([] if con_oai else ["-DSIN_OAI"]), "-c", str(aqui / "bajada.cpp"), "-o", str(prueba_o)], check=True)
    if con_oai:
        inicio = texto_tx.index("static void nbiot_inband_rotation")
        (tmp / "estaticas_tx.inc").write_text(texto_tx[inicio:texto_tx.index("void NB_IoT_TX_procedure")], encoding="latin1")
        commands = json.loads(Path("compile_commands.json").read_text())
        flags = next(shlex.split(c["command"]) for c in commands
                     if c["file"].endswith("/phy_procedures_lte_eNb_NB_IoT.c"))
        includes = [a for a in flags if a.startswith(("-I", "-D", "-m"))]
        oai_o = tmp / "bajada_oai.o"
        subprocess.run(["gcc", "-std=gnu99", "-O2", "-fcommon", "-Wno-packed-bitfield-compat", "-I", str(tmp), *includes, "-c",
                        str(aqui / "bajada_oai.c"), "-o", str(oai_o)], check=True)
        link = shlex.split(Path("CMakeFiles/lte-softmodem.dir/link.txt").read_text())
        link = [a for a in link if not a.startswith("-Wl,-Map=")]
        link[link.index("-o") + 1] = str(exe)
        subprocess.run(link[:1] + ["-Wl,--wrap=main", str(prueba_o), str(oai_o), str(dl_o)] + link[1:] + ["-lstdc++"],
                       check=True)
    else:
        subprocess.run(["g++", str(prueba_o), str(dl_o), "-o", str(exe)], check=True)
    # El SIB1 de la máquina de estados en todas las celdas (O17): sin OAI, contra la especificación
    transmisor = tmp / "transmisor"
    subprocess.run(["g++", *OPCIONES_DL, str(enb.parent / "nb" / "pruebas" / "transmisor.cpp"), str(dl_o), "-o",
                    str(transmisor)], check=True)
    # Los grupos son independientes (cada uno con su semilla): se ejecutan a la vez
    procesos = [("transmisor", subprocess.Popen([str(transmisor)], stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                                                text=True))]
    for grupo in GRUPOS:
        while sum(p.poll() is None for _, p in procesos) >= (os.cpu_count() or 1):
            time.sleep(0.05)
        procesos.append((grupo, subprocess.Popen([str(exe), grupo], stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                                                 text=True)))
    lineas, fallos = [], []
    for grupo, p in procesos:
        out, err = p.communicate()
        lineas += [l for l in out.splitlines() if l.startswith(("huella", " ", "DISTINTO", "NSSS", grupo, "distinta"))
                   or "subtramas 4" in l]
        if p.returncode:
            fallos.append(grupo)
            print(err[-2000:])
    print("\n".join(lineas))
    if fallos:
        sys.exit(f"bajada FAIL en {', '.join(fallos)}: el código nuevo no da lo mismo")

obtenidas = [l for l in lineas if l.startswith("huella ")]
if args.grabar:
    huellas.write_text("# Huellas de nb/phy/dl por grupo de bajada.cpp (grupo, FNV-1a, casos), grabadas al compararla bit a bit con la\n"
                       "# bajada de OAI (8bb4c94 con O8). Son las de OAI salvo en la NSSS, que aquí no lleva el error O15.\n"
                       + "\n".join(obtenidas) + "\n", encoding="utf-8")
    print(f"Grabadas {len(obtenidas)} huellas en {huellas.name}")
else:
    esperadas = [l for l in huellas.read_text(encoding="utf-8").splitlines() if l.startswith("huella ")]
    if obtenidas != esperadas:
        for a, b in zip(esperadas, obtenidas):
            if a != b:
                print("esperada", a, "\nobtenida", b)
        sys.exit("bajada FAIL: huellas distintas de las grabadas con OAI")
print("bajada PASS" + (" (comparada con OAI)" if con_oai else " (huellas grabadas con OAI)"))
