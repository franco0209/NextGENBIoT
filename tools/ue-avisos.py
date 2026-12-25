#!/usr/bin/env python3
"""Avisos (paging) de punta a punta: el eNB entero entre módems simulados y el Open5GS de verdad (docs/ue-simulado.md).

  tools/nucleo.sh                                                       construye la red de detrás; una vez
  tools/ue-avisos.py IMAGEN SALIDA [--snr=40,2,0,-2] [--modems 12] [--rondas 3] [--ajustes "msg3_mcs = 0;"]

Los módems se registran con buena señal, el eNB los duerme por inactividad y se hace ping a todos a la vez: el MME los llama, el eNB
los avisa y cada uno, ya con la SNR que se mide, tiene que oírlo y volver a entrar. Una fila por SNR, con su propia red:
  avisos: los emitidos a un módem que estaba dormido; los que oyen la DCI y, de esos, los que leen el mensaje
  llamadas: una por módem y ronda. El MME insiste tres veces, cada 2 s, y a los 6 s se rinde; contestada, si le llega el Service
    Request; tarde, si se había rendido ya. Tras una ronda con fallos entran todos por su cuenta, con buena señal: el SGW no pide
    otro aviso para un módem hasta que recoge lo que le guarda
  vuelta: ms desde el aviso hasta que el eNB tiene ese Service Request
Va a tiempo real porque el MME cuenta en segundos de verdad: más deprisa, con --ritmo, espera más de lo que esperaría.
--cp: los módems contestan con CONTROL PLANE SERVICE REQUEST, como el SIM7000G.
Deja en SALIDA los registros y tabla.txt. Con 10 dB o más y sin --doppler tiene que contestarse todo: si no, o si el eNB se cae o se
sale de la norma, acaba con error.
"""
import argparse
import glob
import importlib.machinery
import importlib.util
import os
import re
import statistics
import subprocess
import sys
import time
from concurrent.futures import ThreadPoolExecutor

RAIZ = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
_c = importlib.machinery.SourceFileLoader("ue_canal", RAIZ + "/tools/ue-canal.py")
canal = importlib.util.module_from_spec(importlib.util.spec_from_loader("ue_canal", _c))
_c.exec_module(canal)
CONF = {"@BAND@": "8", "@UL_OFFSET@": "-45000000", "@TX_GAIN@": "0", "@MCC@": "999", "@MNC@": "70", "@MME_IP@": "127.0.0.2",
        "@ENB_IP@": "127.0.0.1"}
CENTRO = {25: "929992500L", 6: "931342500L"}
# Lo que el MME escribe cuando no acepta un Service Request (src/mme/emm-sm.c)
RECHAZOS = (r"Service request : (?:Not registered|Unknown UE)|No (?:Security Context|Session Context|active EPS bearers)|"
            r"emm_handle_service_request\(\) failed")


def texto(ruta):
    try:
        with open(ruta, encoding="utf-8", errors="replace") as f:
            return f.read()
    except FileNotFoundError:
        return ""


def docker(*orden, **mas):
    return subprocess.run(["docker", *orden], capture_output=True, text=True, **mas)


def espera(que, segundos):
    fin = time.time() + segundos
    while time.time() < fin:
        if que():
            return True
        time.sleep(.1)
    return False


def pasada(a, biblioteca, snr):
    """Una red, un eNB y sus módems. Devuelve lo que ha fallado y, de cada ronda, las llamadas contestadas y cuántas tarde"""
    dir_ = os.path.join(a.salida, "snr%g" % snr)
    os.makedirs(dir_ + "/red", exist_ok=True)
    conf = texto(RAIZ + "/config/enb.fix21.conf.tmpl")
    for k, v in CONF.items():
        conf = conf.replace(k, v)
    conf = conf.replace("@N_RB_DL@", str(a.prb)).replace(CENTRO[25], CENTRO[a.prb])
    with open(dir_ + "/enb.conf", "w", encoding="utf-8") as f:
        f.write(conf + '\nNB_IoT_ajustes = { ul_receptor = "nuevo"; paging = %d; inactividad = %d; %s };\n' % (a.paging, a.inactividad, a.ajustes))
    n, mme = a.modems, dir_ + "/red/mme.log"
    red = "red-%d-%g" % (os.getpid(), snr)
    ues = [dir_ + "/ue%s.log" % (k + 1 if k else "") for k in range(n)]
    entorno = {"NB_CAPTURA_DIR": "/captura", "NB_UE_IMSI": 1, "NB_UE_MODEMS": n, "NB_UE_CP": int(a.cp), "NB_UE_SNR_REGISTRO": 60,
               "NB_UE_SNR_UL": snr if a.snr_ul is None else a.snr_ul, "NB_UE_SNR_DL": snr, "NB_UE_RITMO_US": a.ritmo, "NB_UE_PLAZO": 10 ** 8,
               "NB_UE_DESPIERTA": "/captura/despierta", "NB_UE_SEPARA": 1500}
    rondas, tope = [], 60 + a.ritmo // 20
    if a.doppler is not None:
        entorno["NB_UE_DOPPLER"] = a.doppler
    try:
        r = docker("run", "-d", "--rm", "--name", red, "--network", "none", "--cap-add", "NET_ADMIN", "--device", "/dev/net/tun",
                   "-v", dir_ + "/red:/captura", a.nucleo)
        if r.returncode or not espera(lambda: os.path.exists(dir_ + "/red/nucleo.listo"), 30):
            return ["la red no arranca: " + (r.stderr or docker("logs", red).stdout).strip()[-200:]], rondas
        r = docker("run", "-d", "--rm", "--name", red + "-enb", "--network", "container:" + red, "--cap-add", "SYS_NICE", "--cap-add",
                   "IPC_LOCK", "--ulimit", "memlock=-1:-1", "-v", dir_ + ":/captura", "-v", biblioteca + ":/opt/nextgenbiot/liboai_device.so:ro",
                   *(x for k, v in entorno.items() for x in ("-e", "%s=%s" % (k, v))), "--entrypoint", "bash", a.imagen, "-ec",
                   "timeout -s INT %d /opt/nextgenbiot/lte-softmodem -O /captura/enb.conf -S > /captura/enb.log 2>&1" % (tope * (1 + 2 * a.rondas)))
        if r.returncode:
            return ["el eNB no arranca: " + r.stderr.strip()], rondas
        # Dormidos, y que el MME lo sepa: su cuenta de módems conectados vuelve a cero
        def reposo():
            cuenta = re.findall(r"Number of eNB-UEs is now (\d+)", texto(mme))
            return cuenta and cuenta[-1] == "0" and all(re.findall(r" (a dormir|HITO AVISADO|se despierta solo)", texto(u))[-1:] == ["a dormir"] for u in ues)
        if not espera(reposo, tope):
            return ["no se han registrado y dormido todos: %d de %d" % (sum(" a dormir" in texto(u) for u in ues), n)], rondas
        def entran(desde):                      # desde esa línea, los módems que han entrado y los que el MME da por perdidos o rechaza
            nuevo, ultimo, quien = texto(mme)[desde:], {}, None
            for x in re.finditer(r"\[(\d+)\] Service request|" + RECHAZOS, nuevo):
                quien = x[1] or quien                # el rechazo va detrás de su petición, y no siempre dice de quién es
                ultimo[quien] = bool(x[1])
            si = {i for i, bien in ultimo.items() if bien}
            return si, set(re.findall(r"Paging to IMSI\[(\d+)\] failed", nuevo)) | set(ultimo) - si
        for ronda in range(1, a.rondas + 1):
            desde = len(texto(mme))
            docker("exec", red, "sh", "-c", "for i in $(seq 101 %d); do ping -c 1 -W 1 10.45.0.$i > /dev/null & done; wait" % (100 + n))
            acaba = espera(lambda: len(set.union(*entran(desde))) >= n and reposo(), tope)
            si, no = entran(desde)
            if not acaba:
                return ["la ronda %d no termina: %d contestadas y %d perdidas" % (ronda, len(si), len(no - si))], rondas
            rondas.append((len(si), len(si & no)))
            if ronda < a.rondas and no - si:
                desde = len(texto(mme))
                with open(dir_ + "/despierta", "w"):
                    pass
                if not espera(lambda: len(entran(desde)[0]) >= n and reposo(), tope):
                    return ["tras la ronda %d solo vuelven %d módems" % (ronda, len(entran(desde)[0]))], rondas
        return [], rondas
    finally:
        for c in (red + "-enb", red):
            docker("stop", "-t", "3", c)


def leer(a, snr):
    dir_ = os.path.join(a.salida, "snr%g" % snr)
    modems, errores, vueltas = {}, [], []
    for ruta in glob.glob(glob.escape(dir_) + "/ue*.log"):
        m = {"desde": None, "duerme": [], "dci": set(), "leidos": set()}
        ultima = avisado = None
        for linea in texto(ruta).splitlines():
            x = re.match(r" *(\d+) \[ *\d+\.\d\] (.*)", linea)
            if not x:
                continue
            t, que = int(x[1]), x[2]
            if y := re.match(r"SIB2: ciclo de avisos.* el módem (\d+) escucha", que):
                modems[int(y[1]) % 1024] = m
            elif que == "a dormir":
                m["desde"] = t
            elif que == "se despierta solo":
                m["duerme"].append((m["desde"], t))
                m["desde"] = avisado = None
            elif y := re.match(r"AVISO: DCI N2 \((\d+)", que):
                ultima = int(y[1])
                m["dci"].add(ultima)
            elif "y uno soy yo" in que:
                m["leidos"].add(ultima)
                m["duerme"].append((m["desde"], t))
                m["desde"], avisado = None, t
            elif que.startswith("HITO RLC_ACK_MSG5") and avisado:
                vueltas.append(t - avisado)
                avisado = None
            elif que.startswith("ERROR "):
                errores.append("%s: %s" % (os.path.basename(ruta), linea.strip()))
        if m["desde"] is not None:
            m["duerme"].append((m["desde"], 1 << 60))
    r = {"avisos": 0, "dci": 0, "leidos": 0}
    for x in re.finditer(r"AVISO a([ \d]+): DCI (\d+)-", texto(dir_ + "/enb.log")):
        t = int(x[2])
        for m in (modems[int(i)] for i in x[1].split()):
            if any(i < t <= j for i, j in m["duerme"]):
                r["avisos"] += 1
                r["dci"] += t in m["dci"]
                r["leidos"] += t in m["leidos"]
    r.update(errores=errores, vuelta=statistics.median(vueltas) if vueltas else None, p90=canal.percentil(vueltas, .9))
    return r


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("imagen")
    p.add_argument("salida")
    p.add_argument("--snr", default="40", help="dB por tono de 15 kHz, separadas por comas (40)")
    p.add_argument("--snr-ul", type=float, help="la de la subida, si es otra")
    p.add_argument("--doppler", type=float, help="desvanecimiento, en Hz")
    p.add_argument("--modems", type=int, default=12, help="hasta 64 (12); con más de 12, este PC no llega a tiempo real")
    p.add_argument("--rondas", type=int, default=3)
    p.add_argument("--paging", type=int, default=1, help="repeticiones de la DCI: 1, 2, 4 u 8 (1)")
    p.add_argument("--inactividad", type=int, default=5, help="segundos (5)")
    p.add_argument("--ajustes", default="", help="más NB_IoT_ajustes")
    p.add_argument("--cp", action="store_true")
    p.add_argument("--prb", type=int, default=6, choices=(6, 25))
    p.add_argument("--ritmo", type=int, default=1000, help="microsegundos por subtrama (1000: tiempo real)")
    p.add_argument("--a-la-vez", type=int, default=6)
    p.add_argument("--nucleo", default="nextgenbiot/nucleo")
    p.add_argument("--herramientas", default="nextgenbiot/compilacion:22.04", help="imagen con g++")
    a = p.parse_args()
    a.salida = os.path.abspath(a.salida)
    snrs = [float(x) for x in a.snr.split(",")]
    os.makedirs(a.salida, exist_ok=True)
    if viejos := glob.glob(glob.escape(a.salida) + "/snr*"):
        sys.exit("%s ya tiene resultados: otra carpeta" % viejos[0])
    antes = time.time()
    biblioteca = canal.compilar(a.herramientas, a.salida)
    with ThreadPoolExecutor(a.a_la_vez) as ex:
        pasadas = dict(zip(snrs, ex.map(lambda s: pasada(a, biblioteca, s), snrs)))
    filas = [("SNR", "avisos", "oye la DCI %", "±", "lee el mensaje %", "±", "llamadas", "contestadas %", "±", "tarde", "vuelta ms", "p90")]
    fallos = {}
    for s in snrs:
        r = leer(a, s)
        fallos[s], rondas = pasadas[s]
        si, tarde, de = sum(x for x, _ in rondas), sum(y for _, y in rondas), a.modems * len(rondas)
        filas.append(("%g" % s, str(r["avisos"]), canal.pct(r["dci"], r["avisos"]), canal.margen(r["dci"], r["avisos"]),
                      canal.pct(r["leidos"], r["dci"]), canal.margen(r["leidos"], r["dci"]), str(de), canal.pct(si, de), canal.margen(si, de), str(tarde),
                      *("-" if v is None else "%.0f" % v for v in (r["vuelta"], r["p90"]))))
        fallos[s] += r["errores"][:3]
        if re.search("Exiting execution|Assertion|Segmentation", texto(a.salida + "/snr%g/enb.log" % s)):
            fallos[s].append("el eNB se ha parado")
        if s >= 10 and a.doppler is None and si < de:
            fallos[s].append("con buena señal, %d llamadas de %d" % (si, de))
    ancho = [max(len(f[i]) for f in filas) for i in range(len(filas[0]))]
    t = "%s, %d PRB, %d módems, %spaging = %d%s\n" % (a.imagen, a.prb, a.modems, "" if a.doppler is None else "desvanecimiento de %g Hz, " % a.doppler,
                                                       a.paging, "; " + a.ajustes if a.ajustes else "")
    t += "\n".join("  ".join(x.rjust(w) for x, w in zip(f, ancho)) for f in filas) + "\n"
    t += "".join("FALLA, SNR %g: %s\n" % (s, x) for s, xs in fallos.items() for x in xs)
    with open(a.salida + "/tabla.txt", "w", encoding="utf-8") as f:
        f.write(t)
    print(t + "%.0f s" % (time.time() - antes))
    return 1 if any(fallos.values()) else 0


if __name__ == "__main__":
    sys.exit(main())
