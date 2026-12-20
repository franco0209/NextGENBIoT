#!/usr/bin/env python3
"""MME mínimo para los oráculos sin radio: solo contesta el S1 Setup del eNB.

Sin S1 Setup, lte-softmodem no arranca la capa física y no transmite nada («Waiting for eNB application
to be ready»). Esto basta para grabar el oráculo DL en reposo y en acceso: no registra UE ni hace NAS.

Uso (dentro del contenedor del eNB, antes de lanzarlo): mme_minimo.py [IP] [registro]
Escucha SCTP en IP:36412 (por defecto 127.0.0.2), contesta cada S1 Setup Request con un S1 Setup Response
fijo (PLMN 999/70, generado con generar_s1setup.py) y anota en el registro cada mensaje S1AP recibido.
Solo usa la biblioteca estándar; compatible con Python 3.5 (Ubuntu 16.04).
"""
import socket
import sys
import time

S1_SETUP_RESPONSE = bytes.fromhex(
    "20110030000003003d401509006e65787467656e62696f742d6f726163756c6f"
    "0069000b000099f90700000001000100574001ff")
S1_SETUP_REQUEST = b"\x00\x11"  # initiatingMessage, procedureCode 17


def main():
    ip = sys.argv[1] if len(sys.argv) > 1 else "127.0.0.2"
    registro = open(sys.argv[2] if len(sys.argv) > 2 else "/dev/stderr", "a", buffering=1, encoding="ascii")
    srv = socket.socket(socket.AF_INET, socket.SOCK_STREAM, socket.IPPROTO_SCTP)
    srv.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    srv.bind((ip, 36412))
    srv.listen(1)
    registro.write("%.3f escuchando en %s:36412\n" % (time.time(), ip))
    while True:
        conn, origen = srv.accept()
        registro.write("%.3f asociacion SCTP desde %s\n" % (time.time(), origen[0]))
        while True:
            datos = conn.recv(65536)
            if not datos:
                registro.write("%.3f asociacion cerrada\n" % time.time())
                conn.close()
                break
            registro.write("%.3f recibido %d bytes: %s\n" % (time.time(), len(datos), datos[:8].hex()))
            if datos[:2] == S1_SETUP_REQUEST:
                conn.send(S1_SETUP_RESPONSE)
                registro.write("%.3f S1 Setup Response enviado\n" % time.time())


if __name__ == "__main__":
    main()
