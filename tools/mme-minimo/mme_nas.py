#!/usr/bin/env python3
"""MME de prueba para el UE simulado (docs/ue-simulado.md).

Contesta el S1 Setup, responde al Initial UE Message con un Downlink NAS Transport (una petición de identidad fija) o,
con «ics», con un Initial Context Setup Request que lleva ese NAS, y anota el NAS de cada Initial UE Message y Uplink
NAS Transport, para comprobar que llega intacto, y que el eNB-UE-S1AP-ID de los siguientes mensajes sea el del Initial
UE de esa conexión (si no, escribe ERROR). No es un MME: no autentica ni crea sesiones. Solo usa la biblioteca estándar.

Uso: mme_nas.py [IP] [registro] [bytes del NAS de bajada] [1 o 2: liberar] [ics]
Un NAS de bajada largo obliga al eNB a partirlo en varios bloques. Con «1», tras el NAS de subida pide liberar el
contexto del UE; con «2», justo detrás del NAS de bajada, sin esperar respuesta.
"""
import os
import select
import socket
import struct
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from mme_minimo import S1_SETUP_REQUEST, S1_SETUP_RESPONSE  # noqa: E402

NAS_BAJADA = bytes.fromhex("075501")  # IDENTITY REQUEST (IMSI)
ID_MME, ID_ENB, ID_NAS = 0, 8, 26
CONTEXTO_INICIAL, DOWNLINK_NAS, INITIAL_UE, UPLINK_NAS, LIBERAR = 9, 11, 12, 13, 23
PIDE_LIBERAR = 18


def longitud(n):
    return bytes([n]) if n < 128 else bytes([0x80 | (n >> 8), n & 0xFF])


def leer_longitud(datos, p):
    n = datos[p]
    if n & 0x80:
        return ((n & 0x3F) << 8) | datos[p + 1], p + 2
    return n, p + 1


def elementos(datos):
    """{id: valor} de los IE de un PDU S1AP (APER) de tipo initiatingMessage."""
    n, p = leer_longitud(datos, 3)
    p += 1  # preámbulo de la SEQUENCE (bit de extensión)
    total = int.from_bytes(datos[p:p + 2], "big")
    p += 2
    r = {}
    for _ in range(total):
        ident = int.from_bytes(datos[p:p + 2], "big")
        n, p = leer_longitud(datos, p + 3)
        r[ident] = datos[p:p + n]
        p += n
    return r


CAUSAS = ("emergency", "highPriorityAccess", "mt-Access", "mo-Signalling", "mo-Data")


def identidad(ie):
    """Causa, S-TMSI (MMEC y M-TMSI) y GUMMEI (PLMN, MMEGI y MMEC) de un Initial UE Message."""
    c = ie[134][0]
    causa = "delay-TolerantAccess" if c == 0x80 else CAUSAS[c >> 4] if c >> 4 < len(CAUSAS) else "0x%02x" % c
    s, g = ie.get(96), ie.get(75)
    stmsi = "%02x%s" % ((s[0] << 8 | s[1]) >> 6 & 0xFF, s[2:6].hex()) if s else "no"
    return "causa=%s s-tmsi=%s gummei=%s" % (causa, stmsi, g[1:].hex() if g else "no")


def comprobar_id(registro, ie, abiertas, mensaje):
    """El par de identidades tiene que ser el de una conexión abierta."""
    enb, mme = ie.get(ID_ENB), ie.get(ID_MME)
    if enb is None or enb not in abiertas or mme != id_mme(enb):
        registro.write("%.3f ERROR %s con eNB-UE-S1AP-ID %s y MME %s; abiertas: %s\n"
                       % (time.time(), mensaje, enb and enb.hex(), mme and mme.hex(), [x.hex() for x in abiertas]))


def nas_de(valor):
    n, p = leer_longitud(valor, 0)
    return valor[p:p + n]


def enviar_de_ue(conn, datos):
    """La señalización de un UE va por un flujo SCTP distinto del 0 (TS 36.412 7); el eNB descarta la del 0."""
    info = struct.pack("=HHIIi", 1, 0, socket.htonl(18), 0, 0)  # struct sctp_sndinfo: flujo 1, PPID de S1AP
    conn.sendmsg([datos], [(socket.IPPROTO_SCTP, 2, info)])  # 2 = SCTP_SNDINFO


def id_mme(enb_id):
    """MME-UE-S1AP-ID de cada conexión: el mismo número que le da el eNB (hasta 255)."""
    return bytes([0, enb_id[-1]])


def bajada_nas(enb_id, nas):
    cuerpo = b"\x00" + (3).to_bytes(2, "big")
    for ident, valor in ((ID_MME, id_mme(enb_id)), (ID_ENB, enb_id), (ID_NAS, longitud(len(nas)) + nas)):
        cuerpo += ident.to_bytes(2, "big") + b"\x00" + longitud(len(valor)) + valor
    return bytes([0x00, DOWNLINK_NAS, 0x40]) + longitud(len(cuerpo)) + cuerpo


def bits(cadena):
    """Octetos de un campo de bits APER, rellenado hasta el siguiente octeto."""
    cadena += "0" * (-len(cadena) % 8)
    return int(cadena, 2).to_bytes(len(cadena) // 8, "big")


def ies(lista):
    """ProtocolIE-Container con criticidad reject."""
    cuerpo = b"\x00" + len(lista).to_bytes(2, "big")
    for ident, valor in lista:
        cuerpo += ident.to_bytes(2, "big") + b"\x00" + longitud(len(valor)) + valor
    return cuerpo


def contexto_inicial(enb_id, nas):
    """INITIAL CONTEXT SETUP REQUEST con un E-RAB (5) que lleva el NAS, como hace un núcleo con el Attach Accept."""
    # E-RABToBeSetupItemCtxtSUReq: preámbulo (con NAS-PDU), e-RAB-ID 5, QCI 9, ARP 8, SGW 127.0.0.2, TEID 1 y el NAS
    portador = (bits("010" "0" "0101" "000") + bytes([9]) + bits("00" "1000" "0" "0") + bits("0" "00011111")
                + bytes([127, 0, 0, 2]) + (1).to_bytes(4, "big") + longitud(len(nas)) + nas)
    lista = b"\x00" + (52).to_bytes(2, "big") + b"\x00" + longitud(len(portador)) + portador
    ambr = bits("00" "010") + (1000000).to_bytes(3, "big") + bits("010") + (1000000).to_bytes(3, "big")
    seguridad = bits("00" + 2 * ("0" + "1100000000000000"))
    cuerpo = ies([(ID_MME, id_mme(enb_id)), (ID_ENB, enb_id), (66, ambr), (24, lista), (107, seguridad),
                  (73, bytes(range(32)))])
    return bytes([0x00, CONTEXTO_INICIAL, 0x00]) + longitud(len(cuerpo)) + cuerpo


def liberar_contexto(enb_id):
    """UE CONTEXT RELEASE COMMAND con el par de identidades (MME 1, eNB) y causa NAS normal-release."""
    cuerpo = b"\x00" + (2).to_bytes(2, "big")
    for ident, crit, valor in ((99, 0x00, id_mme(enb_id) + enb_id), (2, 0x40, b"\x20")):
        cuerpo += ident.to_bytes(2, "big") + bytes([crit]) + longitud(len(valor)) + valor
    return bytes([0x00, LIBERAR, 0x00]) + longitud(len(cuerpo)) + cuerpo


CAUSA_PROTOCOLO, CAUSA_SOBRECARGA = b"\x30", b"\x40"


def pdu(tipo, procedimiento, lista):
    cuerpo = ies(lista)
    return bytes([tipo, procedimiento, 0]) + longitud(len(cuerpo)) + cuerpo


def con_elemento_nuevo(mensaje):
    """El mismo mensaje con un IE que el eNB no conoce, de criticidad ignore: los añade cada versión de la norma."""
    n, p = leer_longitud(mensaje, 3)
    cuerpo = b"\x00" + (int.from_bytes(mensaje[p + 1:p + 3], "big") + 1).to_bytes(2, "big") + mensaje[p + 3:]
    cuerpo += (999).to_bytes(2, "big") + b"\x40\x02\xab\xcd"
    return mensaje[:3] + longitud(len(cuerpo)) + cuerpo


def reinicio(enb_id=None):
    """RESET de toda la interfaz o, con enb_id, solo de esa conexión."""
    tipo = b"\x00"
    if enb_id:
        uno = bytes([0x60, id_mme(enb_id)[-1]]) + enb_id
        tipo = b"\x40\x00" + (91).to_bytes(2, "big") + b"\x00" + longitud(len(uno)) + uno
    return pdu(0x00, 14, [(2, CAUSA_PROTOCOLO), (92, tipo)])


def main():
    ip = sys.argv[1] if len(sys.argv) > 1 else "127.0.0.2"
    registro = open(sys.argv[2] if len(sys.argv) > 2 else "/dev/stderr", "a", buffering=1, encoding="ascii")
    largo = int(sys.argv[3]) if len(sys.argv) > 3 else 0
    libera = sys.argv[4] if len(sys.argv) > 4 else "0"
    ics = len(sys.argv) > 5 and sys.argv[5] == "ics"
    nas_bajada = NAS_BAJADA + bytes((i * 11 + 5) & 0xFF for i in range(len(NAS_BAJADA), largo))
    suceso = sys.argv[6] if len(sys.argv) > 6 else ""      # ver SUCESO en tools/ue-simulado.sh
    cae = suceso if suceso.startswith(("cierra", "aborta")) else ""
    rechaza = suceso == "rechaza"
    if suceso == "tarde":
        registro.write("%.3f MME APAGADO\n" % time.time())
        time.sleep(15)

    def escuchar():
        s = socket.socket(socket.AF_INET, socket.SOCK_STREAM, socket.IPPROTO_SCTP)
        s.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
        s.bind((ip, 36412))
        s.listen(1)
        return s

    srv = escuchar()
    registro.write("%.3f escuchando en %s:36412\n" % (time.time(), ip))
    abiertas = set()

    def caer():
        nonlocal srv, cae
        if cae.startswith("aborta"):     # ABORT de SCTP en vez de SHUTDOWN
            conn.setsockopt(socket.SOL_SOCKET, socket.SO_LINGER, struct.pack("ii", 1, 0))
        cae = ""
        srv.close()
        conn.close()
        abiertas.clear()
        registro.write("%.3f MME CAIDO\n" % time.time())
        time.sleep(3)
        srv = escuchar()
        registro.write("%.3f MME DE VUELTA\n" % time.time())

    while True:
        conn, origen = srv.accept()
        registro.write("%.3f asociacion SCTP desde %s\n" % (time.time(), origen[0]))
        while True:
            if srv in select.select([conn, srv], [], [])[0]:   # el eNB dio la anterior por perdida (corte de red) y vuelve
                registro.write("%.3f asociacion sustituida por otra\n" % time.time())
                conn.close()
                abiertas.clear()
                break
            datos = conn.recv(65536)
            if not datos:
                registro.write("%.3f asociacion cerrada\n" % time.time())
                conn.close()
                break
            registro.write("%.3f recibido %d bytes: %s\n" % (time.time(), len(datos), datos.hex()))
            if datos[:2] == S1_SETUP_REQUEST:
                if rechaza:
                    rechaza = False
                    conn.send(pdu(0x40, 17, [(2, CAUSA_SOBRECARGA), (65, b"\x00")]))   # vuelve en 1 s
                    registro.write("%.3f S1 Setup Failure enviado\n" % time.time())
                    continue
                conn.send(S1_SETUP_RESPONSE)
                registro.write("%.3f S1 Setup Response enviado\n" % time.time())
                continue
            if datos[:2] == bytes([0x20, LIBERAR]):
                registro.write("%.3f UE_CONTEXT_RELEASE_COMPLETE\n" % time.time())
                comprobar_id(registro, elementos(datos), abiertas, "Release Complete")
                abiertas.discard(elementos(datos).get(ID_ENB))
                if cae in ("cierra", "aborta"):
                    caer()
                    break
                continue
            if datos[:2] == bytes([0x20, 14]):
                registro.write("%.3f RESET_ACKNOWLEDGE\n" % time.time())
                abiertas.clear()
                continue
            if datos[:2] == bytes([0x20, CONTEXTO_INICIAL]):
                registro.write("%.3f INITIAL_CONTEXT_SETUP_RESPONSE\n" % time.time())
                comprobar_id(registro, elementos(datos), abiertas, "Initial Context Setup Response")
                continue
            if datos[:2] == bytes([0x40, CONTEXTO_INICIAL]):
                registro.write("%.3f ERROR Initial Context Setup Failure\n" % time.time())
                continue
            if len(datos) < 3 or datos[0] != 0x00:
                continue
            try:
                ie = elementos(datos)
                if datos[1] == INITIAL_UE:
                    abiertas.add(ie[ID_ENB])
                    registro.write("%.3f IDENTIDAD %s\n" % (time.time(), identidad(ie)))
                    registro.write("%.3f INITIAL_UE_NAS %s\n" % (time.time(), nas_de(ie[ID_NAS]).hex()))
                    if suceso == "error":
                        conn.send(pdu(0x00, 15, [(2, CAUSA_PROTOCOLO)]))
                        registro.write("%.3f ERROR_INDICATION enviado\n" % time.time())
                    mensaje = (contexto_inicial if ics else bajada_nas)(ie[ID_ENB], nas_bajada)
                    enviar_de_ue(conn, con_elemento_nuevo(mensaje) if suceso == "nuevo" else mensaje)
                    registro.write("%.3f DOWNLINK_NAS %s enviado\n" % (time.time(), nas_bajada.hex()))
                    if libera == "2":
                        enviar_de_ue(conn, liberar_contexto(ie[ID_ENB]))
                        registro.write("%.3f UE_CONTEXT_RELEASE_COMMAND enviado\n" % time.time())
                elif datos[1] == UPLINK_NAS:
                    comprobar_id(registro, ie, abiertas, "Uplink NAS")
                    registro.write("%.3f UPLINK_NAS %s\n" % (time.time(), nas_de(ie[ID_NAS]).hex()))
                    if cae.endswith("dentro"):
                        caer()
                        break
                    if suceso.startswith("reset"):
                        conn.send(reinicio(ie[ID_ENB] if suceso == "resetuno" else None))
                        registro.write("%.3f RESET enviado\n" % time.time())
                        suceso = ""
                    elif libera == "1":
                        enviar_de_ue(conn, liberar_contexto(ie[ID_ENB]))
                        registro.write("%.3f UE_CONTEXT_RELEASE_COMMAND enviado\n" % time.time())
                elif datos[1] == PIDE_LIBERAR:
                    comprobar_id(registro, ie, abiertas, "UE Context Release Request")
                    registro.write("%.3f UE_CONTEXT_RELEASE_REQUEST causa %s\n" % (time.time(), ie[2].hex()))
                    enviar_de_ue(conn, liberar_contexto(ie[ID_ENB]))
                    registro.write("%.3f UE_CONTEXT_RELEASE_COMMAND enviado\n" % time.time())
                else:
                    registro.write("%.3f procedimiento %d sin atender\n" % (time.time(), datos[1]))
            except (IndexError, KeyError) as e:
                registro.write("%.3f ERROR al leer el PDU: %r\n" % (time.time(), e))


if __name__ == "__main__":
    main()
