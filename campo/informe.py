#!/usr/bin/env python3
"""Hasta dónde llegó una sesión de campo con nextGeNBIot, y qué mirar si se quedó a medias (docs/sesion-campo.md).

  campo/informe.py CARPETA     la que deja scripts/campo/sesion.sh de Narrowcast-NB: enb.log, modem.log, mme.log y ping.log si lo hay

No escribe ni enseña el IMSI. El diagnostico.txt de esa carpeta busca los mensajes del eNB de OAI: con este, la mayoría de sus filas salen a cero."""
import re
import statistics
import sys
from pathlib import Path


def leer(d, nombre):
    p = d / nombre
    return re.sub(r"\x1b\[[0-9;]*m", "", p.read_text(errors="replace")) if p.is_file() else ""


def snr(enb, que):
    v = [float(x) for x in re.findall(r"\[NPUSCH\] formato %s: SNR (-?[\d.]+) dB" % que, enb)]
    return "" if not v else "SNR mediana %.1f dB (de %.1f a %.1f)" % (statistics.median(v), min(v), max(v))


def main():
    if len(sys.argv) != 2 or not Path(sys.argv[1]).is_dir():
        sys.exit(__doc__)
    d = Path(sys.argv[1])
    enb, modem, mme, ping = (leer(d, n) for n in ("enb.log", "modem.log", "mme.log", "ping.log"))

    def n(patron, texto=enb):
        return len(re.findall(patron, texto, re.M))

    registro = re.search(r"^(\d+) .*\+CEREG: 2,[15]\b", modem, re.M)
    pasos = [  # nombre, cuántas veces, si es el primero que falta: qué mirar
        ("Enlace con el MME", n(r"enlace S1 en servicio"), "El MME no contesta: docker logs nb-mme. Si el eNB dice «rechaza el S1 Setup», revisar PLMN y TAC."),
        ("Preámbulos del módem", n(r"detection !!!"), "El módem no ve la celda o el eNB no lo oye. Mirar +CPSI y +CENG en modem.log: si no nombran la celda "
         "3518, el fallo está en la bajada (antena, ganancia, FPGA); si la nombran, en la subida."),
        ("Respuestas (RAR)", n(r"\] RAR: DCI"), "Hubo preámbulos y no se contestó: guardar enb.log, es un fallo nuestro."),
        ("Msg3 recibidos", n(r"SUBIDA recibida: .*Msg3"), "El módem oye la celda, pero no llega su Msg3. Probar el perfil 3."),
        ("Msg4 confirmados", n(r"MSG4 ACK: UE") + n(r"se perdio el ACK del Msg4"), "El Msg3 llega y el Msg4 no se confirma. Probar el perfil 3, que da un turno aunque no se oiga el ACK."),
        ("Conexiones con NAS", n(r"UE \w+: conectado; causa"), "El módem confirma el Msg4 y no llega su primer mensaje. Guardar enb.log y la grabación de subida."),
        ("Registros en el MME", n(r"Attach complete", mme), "Hay conexión pero el registro no acaba. Buscar «reject» y «WARNING» en mme.log."),
        ("El módem se da por registrado", int(bool(registro)), "El MME lo dio por registrado y el módem no: mirar +CEREG y +CEER en modem.log."),
    ]
    ajustes = re.search(r"\[nextGeNBIot\] ajustes NB-IoT: (.*)", enb)
    print("Sesión %s" % d.name)
    print("Ajustes: %s" % (ajustes[1] if ajustes else "(el eNB no llegó a leerlos)"))
    print()
    for nombre, veces, _ in pasos:
        print("  %-32s %s" % (nombre, veces or "—"))
    if registro:
        print("  %-32s %s s desde que se encendió su radio" % ("Tardó en registrarse", registro[1]))
    ultimo = max((k for k, p in enumerate(pasos) if p[1]), default=-1)
    print()
    if ultimo == len(pasos) - 1:
        print("RESULTADO: registrado.")
    else:
        print("RESULTADO: se queda antes de «%s»." % pasos[ultimo + 1][0])
        print("  " + pasos[ultimo + 1][2])

    print("\nRadio")
    ok, mal = n(r"NPUSCH OK"), n(r"NPUSCH NOT OK")
    if ok + mal:
        print("  Subida: %d bloques bien y %d mal. %s" % (ok, mal, snr(enb, "1 recibido")))
    for texto, patron in (("confirmaciones del módem oídas", r"formato 2 ACK"), ("rechazos del módem (NACK)", r"formato 2 NACK"),
                          ("turnos de subida repetidos", r"SUBIDA perdida"), ("conexiones dadas por perdidas", r"se da por perdido|no contesta; se cierra"),
                          ("liberadas y confirmadas", r"conexion liberada \(confirmada"), ("liberadas en total", r"conexion liberada \(")):
        if n(patron):
            print("  %-34s %d" % (texto, n(patron)))
    desbordes = n(r"\[recv\] X300 RX OVERFLOW")
    perdido = re.findall(r"\(([\d.]+) ms en total, \d+ RX OVERFLOW\)", enb)
    print("  RX OVERFLOW: %d%s" % (desbordes, "; el eNB siguió. Subida perdida: %s ms" % perdido[-1] if perdido else ""))
    otros = [x for x in re.findall(r"\[recv\] X300 .*", enb) if "OVERFLOW" not in x]
    for x in otros[:3]:
        print("  " + x)
    tarde = n(r"LLLL|late|tarde")
    if tarde:
        print("  Líneas de envío tardío: %d" % tarde)

    if n(r"AVISO a|el MME llama") or ping:
        print("\nAvisos")
        for texto, patron, donde in (("el eNB lo durmió", r"se pide al MME que lo duerma", enb), ("llamadas del MME", r"el MME llama al modem", enb),
                                     ("avisos emitidos", r"\] AVISO a", enb), ("volvió con S-TMSI", r"conectado; causa \d+, S-TMSI", enb),
                                     ("vuelta aceptada por el MME", r"Control plane service request", mme), ("vuelta rechazada", r"Service reject \[\d+\]", mme)):
            print("  %-34s %d" % (texto, n(patron, donde)))
        if ping:
            print("  pings: %d enviados, %d devueltos" % (n(r"^ping a ", ping), n(r"bytes from", ping)))
        if n(r"pero paging esta apagado"):
            print("  El MME llamó y paging está apagado: poner el perfil 4.")

    fallos = [x.strip()[:200] for x in enb.splitlines() if re.search(r"\[CONFIG\].*(use |no existe|falta|desconocid)|exit_fun|Assertion|Segmentation|terminate called", x)]
    if fallos:
        print("\nEl eNB se paró o avisó de un error:")
        for x in fallos[:5]:
            print("  " + x)


if __name__ == "__main__":
    main()
