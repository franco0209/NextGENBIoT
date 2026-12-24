#!/usr/bin/env python3
"""Mide el eNB entero con mala señal: accesos completos de un UE simulado con ruido y desvanecimiento (docs/ue-simulado.md).

  tools/ue-canal.py IMAGEN SALIDA --snr=-4,-2,0,2 [--accesos 100] [--prb 6|25] [--a-la-vez 12] [VAR=valor ...]

Por cada SNR reparte los accesos en varios contenedores con semillas distintas y resume lo que dicen ue.log y enb.log. Las
VAR son las de tools/ue-simulado.sh (MODEMS=4, DOPPLER=1, CFO=200, SNR_DL=40, UL_ADAPTATIVA=1...); SNR_UL o SNR_DL fija ese sentido y
--snr mueve el otro. Repetir una pasada da el mismo ruido, pero dos configuraciones no lo comparten: en cuanto una tarda
distinto, ve otro trozo. Se comparan como muestras independientes, y por eso la columna «±» (95 %, Wilson).
Con --ritmo 250 el MME, que va con el reloj de verdad, parece más lento y el NAS sale unos 30 ms tarde: los porcentajes
valen, pero los tiempos se miden con --ritmo 1000.
Deja en SALIDA los registros, tabla.txt y puntos.json. Sale con error si el eNB se cae o se sale de la norma, o si el
equipo no dio abasto.
"""
import argparse
import glob
import json
import os
import re
import statistics
import subprocess
import sys
import time
from concurrent.futures import ThreadPoolExecutor

RAIZ = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
RESUMEN = re.compile(r" RESUMEN (.*)$")
PREAMBULO = re.compile(r"preámbulo en la subtrama (\d+), subportadora (\d+)")
DETECTADO = re.compile(rb"at frame (\d+)|estimated subaccier = (\d+)")
ESCUCHA = re.compile(rb"\[NPUSCH\] (?:escucha .*?formato (\d)( \(Msg3\))?|formato (\d) (recibido|perdido|sin senal|ACK|NACK))")

CONEXION = re.compile(rb"Receive MSG3|SUBIDA recibida|already exist SRB|rrc_rlc_add_rlc  SRB")


def compilar(imagen, salida):
    destino = os.path.join(salida, "liboai_device.so")
    orden = ("g++ -std=c++20 -O3 -march=haswell -shared -fPIC -Wl,-Bsymbolic -I/opt/oai/targets/ARCH/COMMON "
             "/nb/sim/ue_simulado.cpp -o /tmp/ue.so; cat /tmp/ue.so")
    with open(destino, "wb") as f:
        subprocess.run(["docker", "run", "--rm", "--network", "none", "-v", RAIZ + "/nb:/nb:ro", "--entrypoint", "bash",
                        imagen, "-ec", orden], stdout=f, check=True)
    return destino


def leer(carpeta):
    """Lo que cuentan los registros de una pasada."""
    r = {"accesos": [], "preambulos": 0, "detectados": 0, "inventados": 0, "msg3": 0, "msg3_bien": 0, "datos_ul": 0,
         "datos_ul_mal": 0, "tarde": 0}
    enviados = set()
    for registro in sorted(glob.glob(glob.escape(carpeta) + "/ue*.log")):   # uno por módem
        suyos = []
        with open(registro, encoding="utf-8", errors="replace") as f:
            for linea in f:
                if m := RESUMEN.search(linea):
                    campos = dict(x.split("=") for x in m[1].split())
                    suyos.append({k: v if k == "etapa" else int(v) for k, v in campos.items()})
                elif m := PREAMBULO.search(linea):
                    enviados.add((int(m[1]) // 10 % 1024, int(m[2])))
                    r["preambulos"] += 1
                elif " RAR: TA " in linea:
                    r["msg3"] += 1
        for antes, x in zip(suyos[-2::-1], suyos[:0:-1]):   # el módem lleva la cuenta desde que arranca
            x["falsas"] -= antes["falsas"]
        r["accesos"] += suyos
    with open(carpeta + "/enb.log", "rb") as f:
        texto = f.read()
    trama = None
    for m in DETECTADO.finditer(texto):
        if m[1]:
            trama = int(m[1])
        elif (trama, int(m[2])) in enviados:
            r["detectados"] += 1
        else:
            r["inventados"] += 1
    # El hilo RRC del eNB prepara el RLC después de mandar el Msg4. Con el equipo ahogado llega detrás del Msg5, que se pierde:
    # eso no es la señal, y la medida no vale
    sin_rlc = False
    for m in CONEXION.finditer(texto):
        if m[0] == b"Receive MSG3":
            sin_rlc = True
        elif m[0] == b"SUBIDA recibida":
            r["tarde"] += sin_rlc
            sin_rlc = False
        else:
            sin_rlc = False
    es_msg3 = False
    for m in ESCUCHA.finditer(texto):
        if m[1]:
            es_msg3 = bool(m[2])
        elif m[3] == b"1":
            if es_msg3:
                r["msg3_bien"] += m[4] == b"recibido"
            else:
                r["datos_ul"] += 1
                r["datos_ul_mal"] += m[4] == b"perdido"
    return r


def pasada(a, vars_, biblioteca, snr, k, veces):
    carpeta = os.path.join(a.salida, "snr%g-%d" % (snr, k))
    os.makedirs(carpeta, exist_ok=True)
    env = dict(os.environ, HERRAMIENTAS=a.herramientas, BIBLIOTECA=biblioteca, PRB=str(a.prb), VECES=str(veces),
               SNR="%g" % snr, SEMILLA_CANAL=str(1 + k), SEMILLA=str(1 + 7919 * k), RITMO_US=str(a.ritmo),
               PLAZO=str(veces * 62000), SEG=str(a.segundos), **vars_)
    p = subprocess.run([RAIZ + "/tools/ue-simulado.sh", a.imagen, carpeta, "normal"], env=env, capture_output=True, text=True)
    with open(carpeta + "/salida.txt", "w", encoding="utf-8") as f:
        f.write(p.stdout + p.stderr)
    fallo = [x.strip() for x in (p.stdout + p.stderr).splitlines() if "FALLA:" in x] if p.returncode else []
    return leer(carpeta), fallo or (["salida %d" % p.returncode] if p.returncode else [])


def percentil(v, q):
    return sorted(v)[min(len(v) - 1, int(q * len(v)))] if v else None


def juntar(partes):
    t = {k: sum(p[k] for p in partes) for k in partes[0] if k != "accesos"}
    ac = [x for p in partes for x in p["accesos"]]
    bien = [x for x in ac if x["ok"]]
    t.update(n=len(ac), bien=len(bien), a_la_primera=sum(x["preambulos"] == 1 for x in bien))
    t["etapas"] = {e: sum(x["etapa"] == e for x in ac if not x["ok"]) for e in ("RAR", "MSG4", "CONECTADO", "CONTENCION", "REENTRADA")}
    for c in ("msg4", "nas"):
        v = [x[c] for x in ac if x[c] >= 0 and (c != "nas" or x["ok"])]
        t[c + "_mediana"], t[c + "_p90"] = (statistics.median(v) if v else None), percentil(v, .9)
    for c in ("bajada_perdida", "subida_repetida", "rlc", "ra", "falsas"):
        t[c] = sum(x.get(c, 0) for x in ac)
    return t


def pct(a, b):
    return "-" if not b else "%.0f" % (100 * a / b)


def margen(a, b):
    """Medio intervalo de Wilson al 95 %, en puntos."""
    if not b:
        return "-"
    p, z = a / b, 1.96
    return "%.0f" % (100 * z * ((p * (1 - p) + z * z / (4 * b)) / b) ** .5 / (1 + z * z / b))


def tabla(puntos):
    cab = ("SNR", "accesos", "% bien", "±", "a la 1ª", "preámb.", "det. %", "invent.", "Msg3 mal %", "Msg4 ms", "p90", "NAS ms", "p90",
           "UL mal %", "DL mal", "RLC", "RA", "DCI falsas", "dónde falla")
    filas = [cab]
    for s, t in puntos:
        n = lambda v: "-" if v is None else "%.0f" % v
        filas.append(("%g" % s, str(t["n"]), pct(t["bien"], t["n"]), margen(t["bien"], t["n"]), pct(t["a_la_primera"], t["n"]),
                      "%.1f" % (t["preambulos"] / max(1, t["n"])), pct(t["detectados"], t["preambulos"]), str(t["inventados"]),
                      pct(t["msg3"] - t["msg3_bien"], t["msg3"]), n(t["msg4_mediana"]), n(t["msg4_p90"]), n(t["nas_mediana"]),
                      n(t["nas_p90"]), pct(t["datos_ul_mal"], t["datos_ul"]), str(t["bajada_perdida"]), str(t["rlc"]), str(t["ra"]), str(t["falsas"]),
                      " ".join("%s:%d" % x for x in t["etapas"].items() if x[1]) or "-"))
    ancho = [max(len(f[i]) for f in filas) for i in range(len(cab))]
    return "\n".join("  ".join(x.rjust(w) for x, w in zip(f, ancho)) for f in filas)


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("imagen")
    p.add_argument("salida")
    p.add_argument("--snr", required=True, help="dB, separadas por comas")
    p.add_argument("--accesos", type=int, default=100, help="por cada SNR")
    p.add_argument("--por-contenedor", type=int, default=12)
    p.add_argument("--prb", type=int, default=6, choices=(6, 25))
    p.add_argument("--a-la-vez", type=int, default=min(12, max(1, (os.cpu_count() or 2) - 4)))
    p.add_argument("--ritmo", type=int, default=250, help="microsegundos por subtrama (1000: tiempo real)")
    p.add_argument("--segundos", type=int, default=300, help="tope por contenedor")
    p.add_argument("--herramientas", default="nextgenbiot/compilacion:22.04", help="imagen con g++ y python3")
    p.add_argument("vars", nargs="*", metavar="VAR=valor")
    a = p.parse_intermixed_args()
    a.salida = os.path.abspath(a.salida)
    os.makedirs(a.salida, exist_ok=True)
    vars_ = dict(x.split("=", 1) for x in a.vars)
    biblioteca = vars_.pop("BIBLIOTECA", None) or compilar(a.herramientas, a.salida)
    snrs = [float(x) for x in a.snr.split(",")]
    n = max(1, round(a.accesos / a.por_contenedor))
    antes = time.time()
    with ThreadPoolExecutor(a.a_la_vez) as ex:
        tareas = [(s, ex.submit(pasada, a, vars_, biblioteca, s, k, a.por_contenedor)) for k in range(n) for s in snrs]
        hechas = [(s, *t.result()) for s, t in tareas]
    puntos = [(s, juntar([r for x, r, _ in hechas if x == s])) for s in snrs]
    fallos = [(s, f) for s, _, fs in hechas for f in fs]
    texto = "%s, %d PRB, %s\n%s\n" % (a.imagen, a.prb, " ".join("%s=%s" % x for x in vars_.items()) or "valores de campo", tabla(puntos))
    tarde = sum(t["tarde"] for _, t in puntos)
    ahogado = tarde > .02 * sum(t["n"] for _, t in puntos)
    if tarde:
        texto += "%s el equipo se retrasó en %d conexiones (RLC preparado después del Msg5)%s\n" % (
            ("NO VALE:", tarde, "; repetir, con menos --a-la-vez si se repite") if ahogado else ("Aviso:", tarde, ""))
    if fallos:
        texto += "FALLOS (%d):\n" % len(fallos) + "\n".join("  SNR %g: %s" % x for x in fallos[:12]) + "\n"
    with open(a.salida + "/tabla.txt", "w", encoding="utf-8") as f:
        f.write(texto)
    with open(a.salida + "/puntos.json", "w", encoding="utf-8") as f:
        json.dump({"vars": a.vars, "prb": a.prb, "puntos": puntos, "fallos": fallos}, f, ensure_ascii=False, indent=1)
    print(texto + "%.0f s" % (time.time() - antes))
    return 1 if fallos or ahogado else 0


if __name__ == "__main__":
    sys.exit(main())
