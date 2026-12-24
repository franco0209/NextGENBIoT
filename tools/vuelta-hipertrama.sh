#!/usr/bin/env bash
# La hipertrama da la vuelta a las 2 h 55 min (O23, docs/correcciones.md). Para no esperar, el eNB arranca con el H-SFN en
# 1021 y la cruza a los 30 s de señal; a la vez, otro igual arranca en 509, donde no hay vuelta. Con la misma radio falsa
# tienen que emitir lo mismo, salvo el SIB1, que lleva los bits altos del H-SFN (los 2 bajos, en el MIB, coinciden).
# Dos casos: un UE que entra 1,3 s antes y al que la vuelta le pilla en mitad de sus 13 turnos de subida, y otro que entra justo en la vuelta.
# Ninguno contesta. Turnos que tienen que salir: 13 seguidos, 6 más (uno cada 5 s, hasta darlo por perdido a los 30 s) y 1
# al cerrar la conexión, para recoger el estado del RLC.
#   tools/vuelta-hipertrama.sh IMAGEN [SEGUNDOS]
set -euo pipefail
cd "$(dirname "$0")/.."
export HERRAMIENTAS=${HERRAMIENTAS:-nextgenbiot/compilacion:22.04}   # con compilador, para la radio falsa
IMG=${1:?imagen}; SEG=${2:-30}; SAL=oraculo/dl/vuelta; VUELTA=$((3 * 10240))
rm -rf "$SAL"; mkdir -p "$SAL"
pids=()
for caso in antes:$((VUELTA - 1300)) justo:$((VUELTA - 5)); do
  for h in 1021 509; do
    HSFN=$h MSG1=$((h * 10240 + ${caso#*:})) SIN_RITMO=1 tools/e1-oraculo-dl.sh "$IMG" "$SAL/${caso%:*}-$h" "$SEG" acceso \
      > "$SAL/${caso%:*}-$h.txt" 2>&1 & pids+=($!)
  done
done
estado=0
for p in "${pids[@]}"; do wait "$p" || estado=1; done
(( estado == 0 )) || { tail -n 5 "$SAL"/*.txt >&2; exit 1; }
python3 - "$SAL" "$VUELTA" <<'PY'
import re
import sys
sal, vuelta = sys.argv[1], int(sys.argv[2])
MIN = 10000   # subtramas que hay que ver después de la vuelta
mal = False
def leer(d):
    h = {}
    for l in open(f"{d}/huellas.txt"):
        m, n, x = l.split()
        assert int(n) == 7680 and int(m) % 7680 == 0, l
        h[int(m) // 7680] = x
    return h
for caso in ("antes", "justo"):
    a, b = leer(f"{sal}/{caso}-1021"), leer(f"{sal}/{caso}-509")
    comun = [s for s in a if s in b]
    tras = sum(s >= vuelta for s in comun)
    dif = [s for s in comun if a[s] != b[s]]
    # El SIB1 (16 repeticiones) va en la subtrama 4 de una de cada dos tramas: cuál, se ve antes de la vuelta
    paridad = {s // 10 % 2 for s in dif if s < vuelta and s % 10 == 4}
    sib1 = [s for s in dif if s % 10 == 4 and s // 10 % 2 in paridad]
    otras = sorted(set(dif) - set(sib1))
    # El aviso final de la captura puede caer en mitad de una línea del registro: se quita
    r1, r2 = (re.sub(r"\[CAPTURA\] \d+ bloques transmitidos registrados\n", "", open(f"{sal}/{caso}-{h}/enb.log", errors="replace").read())
              for h in (1021, 509))
    # Cuándo escucha el eNB cada NPUSCH (trama y subtrama), en los dos: la radio falsa no trae señal, pero sí el momento
    u1, u2 = (re.findall(r"escucha fr (\d+) sf (\d+)", r) for r in (r1, r2))
    n = min(len(u1), len(u2)) - 1
    tramas = [int(f) for f, _ in u1]
    subida = n >= 19 and u1[:n] == u2[:n] and (caso != "antes" or (any(f > 900 for f in tramas) and any(f < 100 for f in tramas)))
    ack, dci = r1.count("MSG4 ACK"), r1.count("DCI N0 content")
    ok = not otras and len(paridad) == 1 and subida and tras >= MIN and ack == 1 and dci == 20 and r1.count("vuelta de la hipertrama") == 1 \
        and "vuelta de la hipertrama" not in r2
    mal |= not ok
    print(f"{caso}: {len(comun)} subtramas, {tras} tras la vuelta; distintas {len(otras)} y {len(sib1)} de SIB1; "
          f"accesos {ack}, turnos de subida {dci}, NPUSCH a la vez {n if subida else 'NO'}: {'bien' if ok else 'MAL'}")
    if otras:
        print("  primeras distintas, desde la vuelta:", [s - vuelta for s in otras[:8]])
print("vuelta de la hipertrama", "FALLA" if mal else "PASS")
sys.exit(mal)
PY
