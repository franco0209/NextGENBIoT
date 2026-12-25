#!/usr/bin/env python3
"""Pone a prueba el MME del fork de Open5GS: los datos de los módems NB-IoT por NAS (mme.gtpu, en su NBIOT.md), con el núcleo entero detrás.

  tools/nucleo.sh                                             construye la red; una vez
  tools/nucleo-banco.py IMAGEN SALIDA                         todas las pruebas, sin cifrar y con EEA2; un minuto y medio
  tools/nucleo-banco.py IMAGEN SALIDA aviso malos --eea 2     solo esas

El eNB y los módems están hechos aquí, sobre pycrate y CryptoMobile, sin nada de lo que se prueba: comprueban la firma y el orden de
todo lo que manda el MME y que cada ping vuelve como salió. Sin radio y sin nuestro eNB; con ellos, tools/ue-avisos.py.
  registro aviso suyo soltar psm tau pdn  lo que hace un módem sano, con pings de 28 a 1500 bytes
  malos desconocido repetido            lo que hay que rechazar sin que el módem de verdad lo note, y peticiones que se pisan
  cortos                                los mensajes NAS de siempre, cortados en cada byte: el MME los tira y sigue en pie
  lte gtpu                              un eNB que no es NB-IoT, y basura al puerto GTP-U del MME
  azar                                  mensajes estropeados, casi todos con buena firma; --azar veces, cada una con su semilla
  apagado                               con --sin-gtpu: apunta qué contesta el MME sin mme.gtpu, para comparar dos versiones con diff
Cada grupo va en su propia red, con nada compartido. Deja en SALIDA los registros y acaba con error si algo falla, si cae un programa
del núcleo o si el SGW deja una petición sin contestar.
"""
import argparse
import itertools
import os
import random
import re
import socket
import struct
import subprocess
import sys
import time
import traceback
from concurrent.futures import ThreadPoolExecutor

RAIZ = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
DENTRO = os.environ.get("BANCO_DENTRO")  # en el contenedor de las pruebas, que es donde están estas bibliotecas
if DENTRO:
    from CryptoMobile import conv
    from CryptoMobile.CM import EEA2, EIA2
    from CryptoMobile.Milenage import Milenage
    from pycrate_asn1dir import S1AP
    from pycrate_mobile.NASLTE import parse_NASLTE_MO, parse_NASLTE_MT
    PDU = S1AP.S1AP_PDU_Descriptions.S1AP_PDU
MME, PLMN = "127.0.0.2", b"\x99\xf9\x07"
K, OPC = bytes.fromhex("465B5CE8B199B49FAA5F0A2EE238A6BC"), bytes.fromhex("E8ED289DEBA952E4283B54E88E6183CA")
TAI = {"pLMNidentity": PLMN, "tAC": b"\x00\x01"}
NB, LTE = 0xe00, 0x1234
TIPOS = {0x42: "ACEPTADO", 0x44: "ATTACH REJECT", 0x46: "DETACH ACCEPT", 0x49: "TAU ACCEPT", 0x4b: "TAU REJECT", 0x4e: "SERVICE REJECT",
         0x4f: "SERVICE ACCEPT", 0x52: "AUTENTICACION", 0x55: "IDENTIDAD", 0x5d: "SMC", 0x60: "EMM STATUS", 0x61: "EMM INFORMATION"}
ESM = {0xc1: "ACTIVAR", 0xcd: "DESACTIVAR", 0xd1: "PDN REJECT", 0xd3: "PDN DISC REJECT", 0xd9: "ESM INFO", 0xe8: "ESM STATUS", 0xeb: "DATOS"}


def ie(i, crit, nombre, v):
    return {"id": i, "criticality": crit, "value": (nombre, v)}


def cod(clase, codigo, crit, nombre, ies):
    PDU.set_val((clase, {"procedureCode": codigo, "criticality": crit, "value": (nombre, {"protocolIEs": ies})}))
    return PDU.to_aper()


def suma(b):
    s = sum(struct.unpack(">%dH" % (len(b) // 2 + len(b) % 2), b + b"\0" * (len(b) % 2)))
    while s >> 16:
        s = (s & 0xffff) + (s >> 16)
    return ~s & 0xffff


def ping(origen, destino, n, num=1, tipo=8):
    datos = bytes((i * 7 + num) & 255 for i in range(n - 28))
    icmp = struct.pack(">BBHHH", tipo, 0, 0, 0x4e42, num) + datos
    icmp = icmp[:2] + struct.pack(">H", suma(icmp)) + icmp[4:]
    ip = struct.pack(">BBHHHBBH4s4s", 0x45, 0, n, 0, 0, 64, 1, 0, socket.inet_aton(origen), socket.inet_aton(destino))
    return ip[:10] + struct.pack(">H", suma(ip)) + ip[12:] + icmp


class Enb:
    def __init__(self, id_):
        self.id, self.n = id_, random.randrange(1, 1 << 23)
        self.s = socket.socket(socket.AF_INET, socket.SOCK_STREAM, socket.IPPROTO_SCTP)
        self.s.setsockopt(socket.IPPROTO_SCTP, 3, 1)  # SCTP_NODELAY: sin esto los mensajes salen a ráfagas de 200 ms
        self.s.setsockopt(socket.IPPROTO_SCTP, 10, struct.pack("@HHHIIIIIi", 0, 0, 0, socket.htonl(18), 0, 0, 0, 0, 0))
        self.s.connect((MME, 36412))
        self.s.send(cod("initiatingMessage", 17, "reject", "S1SetupRequest", [
            ie(59, "reject", "Global-ENB-ID", {"pLMNidentity": PLMN, "eNB-ID": ("macroENB-ID", (id_, 20))}),
            ie(64, "reject", "SupportedTAs", [{"tAC": b"\x00\x01", "broadcastPLMNs": [PLMN]}]), ie(137, "ignore", "PagingDRX", "v256")]))
        assert self.lee(3)[0] == "S1SetupResponse"

    def lee(self, plazo):
        self.s.settimeout(max(plazo, .0005))
        try:
            raw = self.s.recv(65535)
        except (socket.timeout, BlockingIOError):
            return None
        assert raw, "el MME ha cerrado la conexion"
        PDU.from_aper(raw)
        _, v = PDU.get_val()
        return v["value"][0], {x["id"]: x["value"][1] for x in v["value"][1]["protocolIEs"]}


class Modem:
    def __init__(self, enb, n, eea=0):
        self.enb, self.num, self.imsi, self.ip, self.eea = enb, n, "99970" + str(17 * n - 16).zfill(10), "10.45.0.%d" % (100 + n), eea
        self.ul = self.dl = 0
        self.ksi, self.kint, self.kenc, self.guti, self.id, self.mme = 7, None, None, None, None, None
        self.conectado, self.causa, self.ebi, self.firmada = False, None, 5, False
        self.tolera = False  # Open5GS manda sin firma sus rechazos; y en azar se pierden mensajes

    # --- S1AP
    def sitio(self):
        return [ie(100, "ignore", "EUTRAN-CGI", {"pLMNidentity": PLMN, "cell-ID": (self.enb.id << 8, 28)})]

    def inicial(self, nas, causa="mo-Data", s_tmsi=True):
        self.enb.n += 1
        self.id, self.mme, self.conectado, self.firmada = self.enb.n, None, True, False
        ies = [ie(8, "reject", "ENB-UE-S1AP-ID", self.id), ie(26, "reject", "NAS-PDU", bytes(nas)), ie(67, "reject", "TAI", TAI), *self.sitio(),
               ie(134, "ignore", "RRC-Establishment-Cause", causa)]
        if s_tmsi is True:
            s_tmsi = self.guti and self.guti[6:11]
        if s_tmsi:
            ies.append(ie(96, "reject", "S-TMSI", {"mMEC": s_tmsi[:1], "m-TMSI": s_tmsi[1:]}))
        self.enb.s.send(cod("initiatingMessage", 12, "ignore", "InitialUEMessage", ies))

    def sube(self, nas):
        self.enb.s.send(cod("initiatingMessage", 13, "ignore", "UplinkNASTransport", [
            ie(0, "reject", "MME-UE-S1AP-ID", self.mme), ie(8, "reject", "ENB-UE-S1AP-ID", self.id), ie(26, "reject", "NAS-PDU", bytes(nas)),
            *self.sitio(), ie(67, "ignore", "TAI", TAI)]))

    def pide_soltar(self):
        self.enb.s.send(cod("initiatingMessage", 18, "ignore", "UEContextReleaseRequest", [
            ie(0, "reject", "MME-UE-S1AP-ID", self.mme), ie(8, "reject", "ENB-UE-S1AP-ID", self.id),
            ie(2, "ignore", "Cause", ("radioNetwork", "user-inactivity"))]))

    def suelta_hecha(self, mme, enb):
        self.enb.s.send(cod("successfulOutcome", 23, "reject", "UEContextReleaseComplete", [
            ie(0, "ignore", "MME-UE-S1AP-ID", mme), ie(8, "ignore", "ENB-UE-S1AP-ID", enb)]))

    # --- seguridad NAS
    def proteger(self, h, m, cuenta=None, estropea=False, contenedor=None):
        """contenedor: (desde, hasta) de lo que se cifra con la cabecera 5"""
        c = self.ul if cuenta is None else cuenta
        m = bytes(m)
        if self.eea and h in (2, 4):
            m = EEA2(self.kenc, c, 0, 0, m)
        if self.eea and h == 5 and contenedor:
            a, b = contenedor
            m = m[:a] + EEA2(self.kenc, c, 0, 0, m[a:b]) + m[b:]
        cuerpo = bytes([c & 255]) + m
        mac = bytearray(EIA2(self.kint, c, 0, 0, cuerpo))
        if estropea:
            mac[random.randrange(4)] ^= 1 << random.randrange(8)
        if cuenta is None:
            self.ul += 1
        return bytes([h << 4 | 7]) + bytes(mac) + cuerpo

    def abre(self, raw):
        h = raw[0] >> 4
        if raw[0] & 15 != 7 or not h:
            assert not self.firmada or self.tolera and raw[1] in (0x44, 0x4e), "sin firma tras haber firmado: " + raw.hex()
            return raw
        if h == 3:
            self.claves(raw[6:])
        c = self.dl & ~255 | raw[5]
        if c < self.dl:
            c += 256
        assert EIA2(self.kint, c, 0, 1, raw[5:]) == raw[1:5], "firma mala del MME: " + raw.hex()
        assert c == self.dl or self.tolera, "faltan mensajes: %d en vez de %d" % (c, self.dl)
        self.dl, self.firmada = c + 1, True
        return EEA2(self.kenc, c, 0, 1, raw[6:]) if self.eea and h != 3 else raw[6:]

    def claves(self, smc):
        eea, eia = smc[2] >> 4, smc[2] & 15
        assert (eea, eia) == (self.eea, 2), "algoritmos %d/%d" % (eea, eia)
        self.kint, self.kenc = conv.conv_401_A7(self.kasme, 2, eia)[-16:], conv.conv_401_A7(self.kasme, 1, eea)[-16:]
        self.ul = self.dl = 0

    # --- lo que llega: (nombre, bytes NAS en claro, objeto de pycrate)
    def recibe(self, plazo=3):
        fin = time.time() + plazo
        while (x := self.enb.lee(fin - time.time())) is not None or time.time() < fin:
            if x is None:
                continue
            nombre, ies = x
            if nombre == "UEContextReleaseCommand":
                par = ies[99][1]
                if not isinstance(par, dict):
                    self.suelta_hecha(par, self.id)
                    continue
                self.suelta_hecha(par["mME-UE-S1AP-ID"], par["eNB-UE-S1AP-ID"])
                if par["eNB-UE-S1AP-ID"] != self.id:
                    continue
                self.conectado, self.causa = False, ies[2]
                return "SUELTA", ies[2], None
            if nombre == "Paging":
                s = ies[43][1]
                if self.guti and s["mMEC"] + s["m-TMSI"] == self.guti[6:11]:
                    return "AVISO", ies, None
                continue
            if ies.get(8) != self.id:
                continue
            self.mme = ies.get(0, self.mme)
            if nombre == "InitialContextSetupRequest":
                e = ies[24][0]["value"][1]
                self.enb_teid, self.sgw = e["gTP-TEID"], e["transportLayerAddress"]
                self.enb.s.send(cod("successfulOutcome", 9, "reject", "InitialContextSetupResponse", [
                    ie(0, "ignore", "MME-UE-S1AP-ID", self.mme), ie(8, "ignore", "ENB-UE-S1AP-ID", self.id),
                    ie(51, "ignore", "E-RABSetupListCtxtSURes", [{"id": 50, "criticality": "ignore", "value": ("E-RABSetupItemCtxtSURes", {
                        "e-RAB-ID": e["e-RAB-ID"], "transportLayerAddress": (0x7f000001, 32), "gTP-TEID": b"\0\0\x10" + bytes([self.num])})}])]))
                return "CONTEXTO", self.nas(bytes(e["nAS-PDU"]))[1:] if e.get("nAS-PDU") else None, None
            if nombre != "DownlinkNASTransport":
                return nombre, ies, None
            return self.nas(bytes(ies[26]))
        return None, None, None

    def nas(self, raw):
        m = self.abre(raw)
        obj, err = parse_NASLTE_MT(m)
        if m[0] & 15 == 2 and 0 < m[0] >> 4 < 5:
            return ESM.get(m[2], m.hex()), m, None  # pycrate no admite EBI 1 a 4
        assert not err and obj.to_bytes() == m, "pycrate no entiende %s (%s)" % (m.hex(), err)
        return (ESM if m[0] & 15 == 2 else TIPOS).get(m[2 if m[0] & 15 == 2 else 1], m.hex()), m, obj

    def espera(self, que, plazo=3):
        n, m, o = self.recibe(plazo)
        while n == "EMM INFORMATION" and que != n:
            n, m, o = self.recibe(plazo)
        assert n == que, "llega %s en vez de %s: %s" % (n, que, m.hex() if isinstance(m, bytes) else m)
        return m, o

    def nada(self, plazo=.4):
        n, m, _ = self.recibe(plazo)
        while n == "EMM INFORMATION":
            n, m, _ = self.recibe(plazo)
        assert n is None, "no tenia que llegar nada y llega %s %s" % (n, m.hex() if isinstance(m, bytes) else m)

    # --- procedimientos
    def valida(self, m):
        o, err = parse_NASLTE_MO(bytes(m))
        assert not err and o.to_bytes() == bytes(m), "mensaje mio mal hecho: %s (%s)" % (bytes(m).hex(), err)
        return bytes(m)

    def registrar(self, por_nas=True, cap=bytes.fromhex("e06000000004"), resto=b""):
        d = [int(c) for c in self.imsi]
        ident = bytes([d[0] << 4 | 9] + [b << 4 | a for a, b in zip(d[1::2], d[2::2])])
        self.eea_pedida = self.eea
        self.inicial(self.valida(b"\x07\x41\x71\x08" + ident + bytes([len(cap)]) + cap + b"\0\x04\x02\x01\xd0\x11\xf4" + resto), "mo-Signalling", False)
        m, o = self.espera("AUTENTICACION")
        self.ksi, rand, autn = m[2] & 7, m[3:19], m[20:36]
        mil = Milenage(b"\0" * 16)
        mil.set_opc(OPC)
        res, ck, ik, ak = mil.f2345(K, rand)[:4]
        sqn = bytes(a ^ b for a, b in zip(autn, ak))
        assert mil.f1(K, rand, sqn, autn[6:8]) == autn[8:16], "la red no conoce la clave"
        self.kasme = conv.conv_401_A2(ck, ik, PLMN, autn[:6])
        self.sube(b"\x07\x53\x08" + res)
        m, o = self.espera("SMC")
        self.sube(self.proteger(4, bytes.fromhex("075e23093315325476981032f4") if b"\xc1" in m[5 + m[4]:] else b"\x07\x5e"))
        if por_nas:
            m, o = self.espera("ACEPTADO", 5)
        else:
            m, o = self.espera("CONTEXTO", 5)[0]
        assert m[1] == 0x42
        self.guti, self.aceptado = o["GUTI"].to_bytes()[2:], o
        activar = o["ESMContainer"].to_bytes()[2:]
        self.ebi = activar[0] >> 4
        assert socket.inet_aton(self.ip) in activar, "no es su direccion"
        self.sube(self.proteger(2, bytes([7, 0x43, 0, 3, activar[0], 0, 0xc2])))
        self.espera("EMM INFORMATION")
        return o

    def datos(self, ip, fin=None, ebi=None):
        """Un paquete IP en un ESM DATA TRANSPORT. fin: 1, ya no espera nada; 2, solo la respuesta"""
        return self.valida(bytes([(ebi or self.ebi) << 4 | 2, 0, 0xeb]) + struct.pack(">H", len(ip)) + ip
                           + (b"" if fin is None else bytes([0xf0 | fin])))

    def cpsr(self, contenedor=b"", aviso=0, h=None, resto=b"", **mas):
        m = bytes([7, 0x4d, self.ksi << 4 | aviso]) + (b"\x78" + struct.pack(">H", len(contenedor)) + contenedor if contenedor else b"") + resto
        if h is None:
            self.valida(m)
        h = (5 if contenedor else 1) if h is None else h
        return self.proteger(h, m, contenedor=(6, 6 + len(contenedor)) if contenedor else None, **mas)

    def reposo(self):
        self.pide_soltar()
        self.espera("SUELTA")
        time.sleep(.05)

    def eco(self, n=84, num=1):
        p = ping(self.ip, "10.45.0.1", n, num)
        self.sube(self.proteger(2, self.datos(p)))
        self.vuelve(p)

    def vuelve(self, p):
        m, o = self.espera("DATOS")
        assert m[5:][:2] == b"\x45\x00" and m[5:][20] == 0 and m[5:][24:] == p[24:] and len(m) == 5 + len(p), "no es la respuesta: " + m.hex()

    def entra(self):
        """Desde reposo, con un ping dentro; tiene que ir todo bien"""
        p = ping(self.ip, "10.45.0.1", 84, 9)
        self.inicial(self.cpsr(self.datos(p)))
        self.espera("SERVICE ACCEPT")
        self.vuelve(p)

    def rechazo(self, causa=9):
        m, o = self.espera("SERVICE REJECT")
        assert m[2] == causa, "causa %d" % m[2]
        self.espera("SUELTA")

    def lv_guti(self):
        return self.guti[1:11]  # sin el tipo de identidad

    def servicio(self):
        """El SERVICE REQUEST de LTE"""
        b = bytes([0xc7, self.ksi << 5 | self.ul & 31])
        mac = EIA2(self.kint, self.ul, 0, 0, b)
        self.ul += 1
        return b + mac[2:]

    def tras_tau(self, o):
        if not o["GUTI"].get_trans():  # le han dado otro: lo confirma
            self.guti = o["GUTI"].to_bytes()[2:]
            self.sube(self.proteger(2, b"\x07\x4a"))


def baja(m, texto):
    """Un paquete UDP de la red para el módem"""
    s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    s.bind(("10.45.0.1", 0))
    s.sendto(texto, (m.ip, 4000))
    s.close()


def llega(m, texto):
    d, _ = m.espera("DATOS")
    assert d[5:][28:] == texto and d[5:][16:20] == socket.inet_aton(m.ip), "no es el paquete: " + d.hex()


# Las pruebas ---------------------------------------------------------------------------------------------------------
def p_registro(a):
    m = Modem(Enb(NB), 1, a.eea)
    o = m.registrar()
    r = o["EPSNetFeat"] if "EPSNetFeat" in o._by_name else [x for x in o._content if "Feat" in x._name][0]
    print("   ", r.to_bytes().hex(), "EPS network feature support")
    for n in (28, 29, 84, 500, 1358, 1400, 1500):
        m.eco(n, n & 255)
    baja(m, b"hola")
    llega(m, b"hola")


def p_aviso(a):
    m = Modem(Enb(NB), 2, a.eea)
    m.registrar()
    for i in range(3):
        m.reposo()
        textos = [b"uno%d" % i, b"dos%d" % i, b"tres%d" % i]
        for t in textos:
            baja(m, t)
            time.sleep(.01)
        m.espera("AVISO")
        m.inicial(m.cpsr(aviso=1), "mt-Access")
        m.espera("SERVICE ACCEPT")
        for t in textos:
            llega(m, t)
        m.nada(.2)
        m.eco(num=i)


def p_suyo(a):
    m = Modem(Enb(NB), 3, a.eea)
    m.registrar()
    for i in range(3):
        m.reposo()
        m.entra()
        m.eco(num=20 + i)
    # Con el estado de los portadores: contesta con el suyo
    m.reposo()
    m.inicial(m.cpsr(resto=b"\x57\x02\x20\x00"))
    d, o = m.espera("SERVICE ACCEPT")
    assert d == b"\x07\x4f\x57\x02\x20\x00", d.hex()
    m.eco()
    m.reposo()
    p = ping(m.ip, "10.45.0.1", 200, 4)
    m.inicial(m.cpsr(m.datos(p), resto=b"\x57\x02\x20\x00\xd1"))
    d, o = m.espera("SERVICE ACCEPT")
    assert d == b"\x07\x4f\x57\x02\x20\x00", d.hex()
    m.vuelve(p)
    # Con la conexión ya abierta también vale
    p = ping(m.ip, "10.45.0.1", 90, 5)
    m.sube(m.cpsr(m.datos(p)))
    m.espera("SERVICE ACCEPT")
    m.vuelve(p)
    m.eco()
    # Quiere portadores de radio ("active flag"): sus datos siguen yendo por NAS
    m.reposo()
    m.inicial(m.cpsr(aviso=8))
    m.espera("SERVICE ACCEPT")
    m.eco()


def p_soltar(a):
    m = Modem(Enb(NB), 4, a.eea)
    m.registrar()
    p = ping(m.ip, "10.45.0.1", 84, 1)
    m.sube(m.proteger(2, m.datos(p, 2)))
    m.vuelve(p)
    m.espera("SUELTA", 1)
    assert m.causa == ("nas", "normal-release"), m.causa
    m.entra()
    m.sube(m.proteger(2, m.datos(ping(m.ip, "10.45.0.1", 84, 2, tipo=0), 1)))
    m.espera("SUELTA", 1)
    # Dentro del primer mensaje: 2, tras la respuesta; 1, enseguida
    p = ping(m.ip, "10.45.0.1", 84, 3)
    m.inicial(m.cpsr(m.datos(p, 2)))
    m.espera("SERVICE ACCEPT")
    m.vuelve(p)
    m.espera("SUELTA", 1)
    m.inicial(m.cpsr(m.datos(ping(m.ip, "10.45.0.1", 84, 4, tipo=0), 1)))
    m.espera("SERVICE ACCEPT")
    m.espera("SUELTA", 1)
    # Avisado, y dice que él no tiene más: antes de soltarlo hay que darle lo que le espera
    time.sleep(.1)
    baja(m, b"pendiente")
    m.espera("AVISO")
    m.inicial(m.cpsr(m.datos(ping(m.ip, "10.45.0.1", 84, 5, tipo=0), 1), aviso=1), "mt-Access")
    m.espera("SERVICE ACCEPT")
    llega(m, b"pendiente")
    m.espera("SUELTA", 1)
    m.entra()
    m.sube(m.proteger(2, m.datos(ping(m.ip, "10.45.0.1", 84, 6), 0)))
    m.espera("DATOS")
    m.nada()
    m.eco()


def p_psm(a):
    """Dormido del todo no se le puede avisar: lo que le llega espera a que vuelva, aunque él diga que no espera nada"""
    m = Modem(Enb(NB), 14, a.eea)
    o = m.registrar(resto=b"\x6a\x01\x01")  # T3324: a los 2 s de reposo deja de escuchar
    assert o["T3324"].to_bytes() == b"\x6a\x01\x01", o["T3324"].to_bytes().hex()
    nada_mas = m.datos(ping(m.ip, "10.45.0.1", 84, 1, tipo=0), 1)
    for guardado in (b"guardado", None, b"otro"):
        m.reposo() if m.conectado else time.sleep(.1)
        time.sleep(2.2)
        if guardado:
            baja(m, guardado)
            m.nada()
        m.inicial(m.cpsr(nada_mas))
        m.espera("SERVICE ACCEPT")
        if guardado:
            llega(m, guardado)
        m.espera("SUELTA", 1)


def p_tau(a):
    m = Modem(Enb(NB), 5, a.eea)
    m.registrar()
    def tau(tipo, h, resto=b""):
        return m.proteger(h, m.valida(bytes([7, 0x48, m.ksi << 4 | tipo, 11, 0xf6]) + m.lv_guti() + resto))
    m.reposo()
    m.inicial(tau(0, 1), "mo-Signalling")
    d, o = m.espera("TAU ACCEPT")
    m.tras_tau(o)
    m.espera("SUELTA")
    m.entra()
    m.reposo()
    m.inicial(tau(8, 1), "mo-Signalling")  # active flag
    d, o = m.espera("TAU ACCEPT")
    m.tras_tau(o)
    m.eco()
    m.nada()
    m.sube(tau(0, 2))  # ya conectado: Open5GS suelta igual
    d, o = m.espera("TAU ACCEPT")
    m.tras_tau(o)
    m.espera("SUELTA")
    m.inicial(tau(0, 1, b"\xf2"), "mo-Signalling")  # signalling active
    d, o = m.espera("TAU ACCEPT")
    m.tras_tau(o)
    m.eco()
    m.nada()
    m.reposo()
    baja(m, b"tras el tau")
    m.espera("AVISO")
    m.inicial(tau(0, 1), "mt-Access")
    d, o = m.espera("TAU ACCEPT")
    m.tras_tau(o)
    llega(m, b"tras el tau")
    m.eco()


def p_malos(a):
    e = Enb(NB)
    m = Modem(e, 6, a.eea)
    m.registrar()
    q = lambda i: m.datos(ping(m.ip, "10.45.0.1", 84, i))
    # Conectado: datos que no se pueden creer
    m.sube(m.proteger(2, q(1), cuenta=m.ul, estropea=True))
    m.nada()
    m.sube(q(2))  # sin firma: Open5GS tira la conexión por la que llega
    m.nada()
    m.entra()
    m.sube(m.proteger(2, q(3), cuenta=m.ul - 1))  # repetido
    m.nada()
    m.sube(m.proteger(2, q(4), cuenta=m.ul - 2))
    m.nada()
    if a.eea:
        m.entra()  # no se descifra: Open5GS no lo entiende y tira la conexión
    m.eco(num=30)
    m.sube(m.proteger(2, m.datos(ping(m.ip, "10.45.0.1", 84, 5), ebi=9)))  # un portador que no tiene
    d, o = m.espera("ESM STATUS")
    assert d == b"\x92\x00\xe8\x2b", d.hex()
    m.sube(m.proteger(2, m.datos(b"")))
    m.nada()
    m.eco(num=31)
    otro = ping("10.45.0.77", "10.45.0.1", 84, 6)
    m.sube(m.proteger(2, m.datos(otro)))
    m.nada()
    m.eco(num=32)
    # Desde reposo: peticiones que no se pueden creer. Se rechazan, se suelta, y el módem de verdad no lo nota
    casos = [lambda: m.cpsr(cuenta=m.ul, estropea=True), lambda: m.cpsr(q(7), cuenta=m.ul, estropea=True), lambda: m.cpsr(cuenta=m.ul - 1),
             lambda: m.cpsr(q(8), cuenta=m.ul - 1), lambda: m.cpsr(cuenta=m.ul + 256), lambda: bytes([7, 0x4d, m.ksi << 4]),
             lambda: bytes([7, 0x4d, m.ksi << 4, 0x78, 0, 4]) + q(9)[:4]]
    for c in casos:
        m.reposo()
        m.inicial(c())
        m.rechazo()
        m.entra()
    m.reposo()  # dice que no tiene clave
    k, m.ksi = m.ksi, 7
    m.inicial(m.cpsr())
    m.ksi = k
    m.rechazo()
    m.entra()
    # Con la cuenta por encima de 256, uno falso que dice traer claves nuevas: el módem de verdad sigue entrando
    for salto in (250, 262, 511, 515):
        m.ul = salto
        m.reposo()
        m.entra()
    for h in (3, 4, 1, 2):
        m.sube(m.proteger(h, b"\x07\x5e", cuenta=0, estropea=True))
        m.nada(.1)
        if not (a.eea and h in (2, 4)):
            m.reposo()  # si no, ya ha tirado la conexión
        m.entra()
        m.reposo()
        m.inicial(m.proteger(h, bytes([7, 0x4d, m.ksi << 4]), cuenta=m.ul, estropea=True))
        m.nada(.1) if a.eea and h == 4 else m.rechazo()  # descifrado con otra cuenta no hay quien lo entienda
        m.entra()
    m.reposo()  # contenedor sin cifrar
    m.inicial(m.cpsr(q(10), h=1))
    m.rechazo(111)
    m.entra()
    # Rechazado mientras se le está avisando: el aviso sigue valiendo
    m.reposo()
    baja(m, b"sigue")
    m.espera("AVISO")
    m.inicial(m.cpsr(aviso=1, cuenta=m.ul, estropea=True))
    m.rechazo()
    m.inicial(m.cpsr(aviso=1), "mt-Access")
    m.espera("SERVICE ACCEPT")
    llega(m, b"sigue")
    # Contenedores raros, bien firmados
    m.tolera = True
    for c in (b"\x52", b"\x52\0", b"\x52\0\xeb", b"\x52\0\xeb\xff\xff", b"\x52\0\xeb\0\x05\x45", b"\x07\x4d\0",
              b"\xff" * 40, b"\x52\0\xff\0", b"\x02\x07\xd0", b"\x02\x07\xd0\x11", b"\x02\x08\xd2\x05"):
        m.reposo()
        m.inicial(m.cpsr(c, h=5))
        m.espera("SERVICE ACCEPT")
        m.nada(.1)
        m.eco(num=33)
    for r in (b"\x78", b"\x78\0", b"\x78\xff\xff\1", b"\x78\0\0", b"\x67\0", b"\x67\x02\1\2",
              b"\x57", b"\x57\x02", b"\x57\0", b"\x57\x20" + b"\1" * 32, b"\xd0" * 30, b"\0", b"\x13\x05"):
        m.reposo()
        m.inicial(m.cpsr(resto=r, h=5))
        while m.recibe(.15)[0]:
            pass
        if m.conectado and m.mme is not None:
            m.reposo()
        m.entra()


def p_repetido(a):
    """Un módem que se repite: dos veces seguidas en la misma conexión, y un dato y adiós, muchas veces"""
    m = Modem(Enb(NB), 12, a.eea)
    m.registrar()
    for _ in range(3):
        m.sube(m.cpsr())  # nada más registrarse
    for _ in range(3):
        m.espera("SERVICE ACCEPT")
    m.eco()
    m.reposo()
    for i in range(20):  # el eNB pide soltar a la vez que el MME
        m.entra()
        m.sube(m.proteger(2, m.datos(ping(m.ip, "10.45.0.1", 84, 7, tipo=0), 1)))
        m.pide_soltar()
        m.espera("SUELTA", 1)
        time.sleep(.02)
    for i in range(60):
        p = ping(m.ip, "10.45.0.1", 60, i, tipo=0)
        m.inicial(m.cpsr(m.datos(p, 1)))
        m.espera("SERVICE ACCEPT")
        m.espera("SUELTA", 1)
        time.sleep(.01)
    for i in range(20):
        p = ping(m.ip, "10.45.0.1", 60, i)
        m.inicial(m.cpsr())
        m.espera("SERVICE ACCEPT")
        for _ in range(3):
            m.sube(m.cpsr())
        for _ in range(3):
            m.espera("SERVICE ACCEPT")
        m.sube(m.proteger(2, m.datos(p, 2)))
        m.vuelve(p)
        m.espera("SUELTA", 1)
        time.sleep(.01)
    time.sleep(10)  # si al SGW le faltara algo por contestar, el MME ya se habría rendido
    m.entra()


def p_desconocido(a):
    e = Enb(NB)
    m = Modem(e, 7, a.eea)
    m.registrar()
    m.reposo()
    m.inicial(m.cpsr(cuenta=m.ul), s_tmsi=m.guti[6:7] + b"\x12\x34\x56\x78")
    m.rechazo()
    m.inicial(m.cpsr(cuenta=m.ul), s_tmsi=None)
    m.rechazo()
    m.entra()
    # Dado de baja: no se le atiende hasta que se registre
    m.sube(m.proteger(2, b"\x07\x45\x01\x0b\xf6" + m.lv_guti()))
    m.espera("DETACH ACCEPT")
    m.espera("SUELTA")
    time.sleep(.3)
    m.inicial(m.cpsr())
    m.rechazo()
    m.dl = 0
    m.registrar()
    m.eco()
    # Antes de acabar de registrarse: nada
    n = Modem(e, 8, a.eea)
    n.inicial(b"\x07\x4d\x00", s_tmsi=None)
    n.rechazo()


def p_lte(a):
    """Un eNB que no es NB-IoT: todo como siempre"""
    e = Enb(LTE)
    m = Modem(e, 9, a.eea)
    m.registrar(por_nas=False)
    g = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    g.bind(("127.0.0.1", 2152))
    g.settimeout(2)
    baja(m, b"por el tunel")
    d = g.recv(3000)
    assert d[1] == 255 and d[4:8] == b"\0\0\x10\x09" and d.endswith(b"por el tunel"), d.hex()
    m.sube(m.proteger(2, m.datos(ping(m.ip, "10.45.0.1", 84, 1))))
    n, d, _ = m.recibe(1)
    print("    ESM DATA TRANSPORT en LTE:", n, d.hex() if isinstance(d, bytes) else d)
    m.pide_soltar()
    while m.conectado:
        assert m.recibe(3)[0]
    m.inicial(m.cpsr())
    m.nada(1)
    # Pasa a NB-IoT, y vuelve: los datos van detrás
    if a.gtpu:
        n = Enb(NB)
        m.enb = n
        m.entra()
        baja(m, b"por nas")
        llega(m, b"por nas")
        fin = [d for d in iter(lambda: escucha(g), None)]
        print("    al tunel viejo:", [x[1] for x in fin])
        m.reposo()
        m.enb = e
        m.inicial(m.servicio())
        m.espera("CONTEXTO")
        time.sleep(.2)
        baja(m, b"otra vez")
        d = g.recv(3000)
        assert d.endswith(b"otra vez"), d.hex()


def oye(m, plazo=.5):
    r = []
    while (x := m.recibe(plazo))[0]:
        d = x[1][0] if x[0] == "CONTEXTO" and x[1] else x[1]
        r.append("%s/%d" % (x[0], len(d)) if isinstance(d, (bytes, bytearray)) else "SUELTA %s" % (d,) if x[0] == "SUELTA" else x[0])
    return " ".join(r) or "nada"


def p_apagado(a):
    """Sin mme.gtpu: apunta lo que contesta a cada cosa un eNB NB-IoT, para comparar dos versiones"""
    e = Enb(NB)
    m = Modem(e, 13, a.eea)
    m.tolera = True
    g = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    g.bind(("127.0.0.1", 2152))

    def tunel():
        print("        por el tunel ->", *["%d/%d" % (d[1], len(d)) for d in iter(lambda: escucha(g), None)])

    def suelta():
        if m.conectado and m.mme is not None:
            m.pide_soltar()
            print("        al soltar ->", oye(m, .3))
        m.conectado = False
        time.sleep(.05)

    def di(que, accion, fin=True):
        accion()
        print("   ", que, "->", oye(m), flush=True)
        if fin:
            suelta()

    q = lambda i: m.datos(ping(m.ip, "10.45.0.1", 84, i))
    tau = lambda tipo, h=1, resto=b"", **k: m.proteger(h, bytes([7, 0x48, m.ksi << 4 | tipo, 11, 0xf6]) + m.lv_guti() + resto, **k)
    m.registrar(por_nas=False)
    print("    registrado con Initial Context Setup")
    baja(m, b"uno")
    tunel()
    di("datos por NAS", lambda: m.sube(m.proteger(2, q(1))), False)
    di("datos por NAS con la firma mala", lambda: m.sube(m.proteger(2, q(2), cuenta=m.ul, estropea=True)), False)
    di("CPSR conectado", lambda: m.sube(m.cpsr()))
    di("CPSR", lambda: m.inicial(m.cpsr()))
    di("CPSR con datos", lambda: m.inicial(m.cpsr(q(3))))
    di("CPSR con datos, cabecera 1", lambda: m.inicial(m.cpsr(q(4), h=1)))
    di("CPSR con la firma mala", lambda: m.inicial(m.cpsr(cuenta=m.ul, estropea=True)))
    di("servicio", lambda: m.inicial(m.servicio()), False)
    baja(m, b"dos")
    tunel()
    suelta()
    di("datos con el modem dormido", lambda: baja(m, b"tres"))
    di("contesta al aviso", lambda: m.inicial(m.servicio()), False)
    tunel()
    suelta()
    for t, r in ((0, b""), (8, b""), (0, b"\xf2"), (0, b"\xf1")):
        di("TAU %d %s" % (t, r.hex()), lambda: m.inicial(tau(t, 1, r), "mo-Signalling"))
    di("servicio tras los TAU", lambda: m.inicial(m.servicio()), False)
    di("TAU conectado", lambda: m.sube(tau(0, 2)))
    di("cabecera 5 de otro mensaje", lambda: m.inicial(tau(0, 5)))
    di("cabecera 6", lambda: m.inicial(b"\x67" + bytes(12)))
    di("servicio con la firma mala", lambda: m.inicial(m.servicio()[:2] + b"\0\0"))
    m.dl = 0
    m.registrar(por_nas=False)
    print("    registrado otra vez")
    di("segunda conexion", lambda: m.sube(m.proteger(2, m.valida(b"\x02\x09\xd0\x11\x28\x08\x07segunda"))), False)
    di("baja", lambda: m.sube(m.proteger(2, b"\x07\x45\x01\x0b\xf6" + m.lv_guti())))
    di("CPSR de baja", lambda: m.inicial(m.cpsr()))
    di("servicio de baja", lambda: m.inicial(m.servicio()))
    s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    s.connect((MME, 2152))
    s.send(bytes.fromhex("320100040000000000010000"))
    try:
        s.settimeout(.5)
        print("    eco GTP-U al MME ->", len(s.recv(100)))
    except OSError as x:
        print("    eco GTP-U al MME ->", type(x).__name__)


def escucha(s):
    s.settimeout(.3)
    try:
        return s.recv(3000)
    except socket.timeout:
        return None


def p_gtpu(a):
    """Basura al puerto GTP-U del MME, y lo que manda la norma"""
    m = Modem(Enb(NB), 10, a.eea)
    m.registrar()
    rnd = random.Random(a.semilla)
    s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    s.bind(("127.0.0.1", 0))
    s.connect((MME, 2152))
    s.send(bytes.fromhex("320100040000000000010000"))
    r = escucha(s)
    assert r and r[1] == 2 and r[8:10] == b"\0\1", r
    err = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    err.bind(("127.0.0.9", 2152))
    err.settimeout(1)
    err.sendto(struct.pack(">BBHI", 0x30, 255, 84, 0x7fffffff) + ping("10.45.0.1", m.ip, 84), (MME, 2152))
    r = err.recv(3000)
    assert r[1] == 26 and b"\x10\x7f\xff\xff\xff" in r, r.hex()
    s.send(bytes.fromhex("30fe000000000001"))  # End Marker
    fin = time.time() + min(a.segundos, 8)
    n = 0
    while time.time() < fin:
        t = rnd.choice([0, 1, 2, 5, 9, 17, 40, 300, 0x7fffffff, 0xffffffff, rnd.randrange(1 << 32)])
        cuerpo = rnd.choice([b"", ping("10.45.0.1", m.ip, 84), ping("10.45.0.1", "10.45.0.200", 84), rnd.randbytes(rnd.randrange(60)),
                             b"\x60" + bytes(39)])
        bits, tipo = rnd.choice([0x30, 0x30, 0x34, 0x32, 0x36, 0x37, 0x20, 0x48]), rnd.choice([255, 255, 255, 1, 2, 26, 31, 254, 77])
        p = bytearray(struct.pack(">BBHI", bits, tipo, rnd.choice([len(cuerpo), 0, 65535]), t)
                      + rnd.choice([b"", bytes(4), b"\0\0\0\x85\1\0\0\0"]) + cuerpo)
        if rnd.random() < .3:
            p = p[:rnd.randrange(len(p) + 1)]
        s.send(p)
        n += 1
        if n % 50 == 0:
            time.sleep(.005)
    print("    %d paquetes" % n)
    time.sleep(.3)
    while m.recibe(.05)[0]:
        pass
    m.eco() if m.conectado else m.entra()


def p_azar(a):
    """Mensajes estropeados, casi todos bien firmados para que lleguen hasta el fondo"""
    rnd = random.Random(a.semilla)
    e = Enb(NB)
    m = Modem(e, 20 + a.semilla % 40, a.eea)
    m.registrar()
    m.tolera = True
    fin, n, firmes, cuenta, ultima = time.time() + a.segundos, 0, 0, {}, 0
    while time.time() < fin:
        p = ping(m.ip, "10.45.0.1", 40, n & 255)
        d = bytes([m.ebi << 4 | 2, 0, 0xeb]) + struct.pack(">H", len(p)) + p + rnd.choice([b"", b"\xf0", b"\xf1", b"\xf2"])
        c = lambda x: bytes([7, 0x4d, m.ksi << 4 | rnd.randrange(16)]) + b"\x78" + struct.pack(">H", len(x)) + x
        base = rnd.choice([d, d, c(d), c(d), c(d) + b"\x57\x02\x20\x00\xd1", bytes([7, 0x4d, m.ksi << 4]),
                           bytes([7, 0x4d, m.ksi << 4 | 1]) + b"\x57\x02\x20\x00",
                           c(b"\x02\x09\xd0\x31\x28\x09\x08internet"), c(b"\x02\x0a\xd2\x05"), c(b"\x52\x00\xe8\x2b"),
                           bytes([7, 0x4d, m.ksi << 4, 0x67, 5, 9, 1, 2, 3, 4])])
        b = bytearray(base)
        for _ in range(rnd.choice([0, 1, 1, 2, 4])):
            i = rnd.randrange(len(b)) if b else 0
            q = rnd.random()
            if not b or q < .1:
                b[i:i] = rnd.randbytes(rnd.randrange(1, 9))
            elif q < .3:
                del b[i:]
            elif q < .4:
                del b[i:i + rnd.randrange(1, 5)]
            elif q < .7:
                b[i] = rnd.choice([0, 1, 0x7f, 0x80, 0xff, rnd.randrange(256)])
            else:
                b[i] ^= 1 << rnd.randrange(8)
        # Los mensajes nuevos y lo que pasa por un SERVICE REQUEST; los demás de siempre, en p_cortos
        if not (b and b[0] >> 4 >= 12) and (len(b) < 3 or b[0] == 7 and b[1] != 0x4d or b[0] & 15 == 2 and b[2] != 0xeb):
            continue
        firma_falsa = 1 <= b[0] >> 4 <= 4  # dice que va firmado; el MME no mira el resto del byte
        h = rnd.choice([0, 1, 2, 2, 5, 5, 5, 5]) if b[:1] != b"\x07" else rnd.choice([0, 1, 1, 1, 2, 5, 5, 5, 5, 5])
        if firma_falsa and h == 0:
            continue  # Open5GS obedece un mensaje ESM con la firma mala, y uno de desconexión deja al módem sin red (NBIOT.md, límites)
        q = rnd.random()
        n += 1
        lon = b[4] << 8 | b[5] if len(b) > 5 and b[3] == 0x78 else 0
        x = bytes(b) if h == 0 else m.proteger(h, b, cuenta=None if q > .1 else max(0, m.ul - 1 - rnd.randrange(3)), estropea=q < .05,
                                               contenedor=(6, 6 + lon) if lon and 6 + lon <= len(b) else None)
        if rnd.random() < .02:
            x = x[:rnd.randrange(8, max(9, len(x) + 1))]
        ip = b[11:] if b[0] == 7 else b[5:]
        if ip and ip[0] >> 4 == 6:
            continue  # aquí solo hay IPv4
        dentro = m.conectado and m.mme is not None  # por radio, entrar tarda mucho más
        time.sleep(max(0, ultima + a.ritmo * (1 if dentro else 3) - time.time()))
        ultima = time.time()
        if dentro:
            m.sube(x)
        else:
            m.inicial(x, rnd.choice(["mo-Data", "mt-Access"]))
        firmes += h and q > .1
        plazo = .03
        while (r := m.recibe(plazo))[0]:
            cuenta[r[0]] = cuenta.get(r[0], 0) + 1
            plazo = .003
            if r[0] in ("AUTENTICACION", "DETACH ACCEPT", "ATTACH REJECT"):
                plazo = .2
        if m.conectado and rnd.random() < .5:
            if m.mme is None:
                m.conectado = False
            else:
                m.pide_soltar()
                m.recibe(.05)
                ultima = time.time()
        if n % 25 == 0:  # ¿sigue atendiéndole?
            while m.recibe(.02)[0]:
                pass
            if m.conectado and m.mme is not None:
                m.pide_soltar()
                m.recibe(.3)
            time.sleep(a.ritmo * 3)
            m.inicial(m.cpsr())
            r = m.recibe(1)
            ultima = time.time()
            while r[0] in ("SUELTA", "AVISO", "DATOS"):
                r = m.recibe(1)
            assert r[0] == "SERVICE ACCEPT", "tras %d mensajes llega %s; el ultimo %s, cabecera %d" % (n, r[0], b.hex(), h)
    print("    %d mensajes, %d con buena firma; recibido %s" % (n, firmes, cuenta))
    while m.recibe(.1)[0]:
        pass
    z = Modem(e, 62, a.eea)
    z.registrar()
    z.eco()
    z.reposo()
    z.entra()


def p_cortos(a):
    """Los mensajes NAS de siempre, cortados en cada byte: de un módem que la red no conoce, y de uno registrado, sin firma y bien firmados"""
    e = Enb(NB)
    numeros = itertools.cycle(range(20, 60))

    def nuevo():
        m = Modem(e, next(numeros), a.eea)
        m.registrar()
        m.tolera = True
        return m

    def lee(m, plazo):
        m.firmada = False  # Open5GS contesta a algunos sin firma
        return m.recibe(plazo)[0]

    def escurre(m):
        while lee(m, .006):
            pass

    def conectado(m):
        if m.conectado and m.mme is not None:
            return m
        m.inicial(m.cpsr())
        while (r := lee(m, .5)) not in (None, "SERVICE ACCEPT", "SERVICE REJECT"):
            pass
        return m if r == "SERVICE ACCEPT" else nuevo()  # el mensaje cortado valía, y ha cambiado su registro

    m = nuevo()
    x = bytes.fromhex
    ident, cap = x("08 99990700 00000010"), x("07 e060 00000000 04")
    guti, internet = b"\x0b\xf6" + m.lv_guti(), b"\x28\x09\x08internet"
    viejos = [
        x("074171") + ident + cap + x("0004 0201d011"),                          # ATTACH REQUEST, sin nada opcional
        x("074800") + guti + b"\x58" + cap + x("57022000 f2"),                    # TAU REQUEST
        x("c7001234"), x("c71f123456"), x("d7001234"),                           # SERVICE REQUEST
        x("074c00 05f4") + m.guti[7:11] + x("57022000"), x("074501") + guti,     # EXTENDED SERVICE REQUEST, DETACH REQUEST
        x("0753 08 0102030405060708"), x("075c15 300e") + b"\x11" * 14,          # autenticación: respuesta y fallo
        x("0756") + ident, x("075e 23093315325476981032f4"), x("075f17"),        # identidad, SECURITY MODE COMPLETE y REJECT
        x("0743 0003 5200c2"), x("074a"), x("0751"), x("07606f"),                # ATTACH, TAU y GUTI COMPLETE, EMM STATUS
        x("0763 05 0102030405"), x("0768 01 0003 010203"), x("074d00 780003 5200eb"),
        x("0209d031") + internet, x("020ad205"), x("020dda") + internet,
        # Faltan los dos de pedir portadores (0xd4 y 0xd6): el MME los pasa al SMF, y un filtro cortado lo tumba (NBIOT.md, límites)
        x("5200c2"), x("5200c31a"), x("5200c6"), x("5200ca"), x("5200ce"), x("5200e82b"), x("5200eb 0005 4500000000")]
    n = 0
    for b in viejos:
        for k in range(len(b)):
            corto = b[:k]
            if corto == x("0209d031"):  # entero: pide otra vez la red que ya tiene, y el SMF de Open5GS no contesta a eso
                continue
            d = Modem(e, 63, a.eea)
            d.tolera = True
            d.inicial(corto, s_tmsi=None)
            escurre(d)
            for c in (lambda: m.proteger(2, corto), lambda: corto):
                m = conectado(m)
                m.sube(c())
                escurre(m)
            if m.conectado and m.mme is not None:
                m.pide_soltar()
                escurre(m)
            m.inicial(corto)
            escurre(m)
            m.conectado = False
            n += 4
    for h in range(1, 6):  # y cortados dentro de la cabecera de seguridad
        for k in range(1, 9):
            for desde in (d.inicial, m.inicial):
                m = conectado(m)
                corto = m.proteger(h, x("07606f"))[:k]
                m.sube(corto)
                escurre(m)
                desde(corto)
                escurre(d)
                m.conectado = False
                n += 2
    print("    %d mensajes" % n)
    for m in (nuevo(), nuevo()):
        m.eco()
        m.reposo()
        m.entra()


def p_pdn(a):
    """Una segunda conexión de datos (abonado con dos redes): se abre, lleva datos y se cierra por NAS"""
    import pymongo
    db = pymongo.MongoClient("127.0.0.1")["open5gs"]
    m = Modem(Enb(NB), 11, a.eea)
    s = db.subscribers.find_one({"imsi": m.imsi})
    otra = dict(s["slice"][0]["session"][0], name="segunda")
    otra.pop("ue", None)
    db.subscribers.update_one({"imsi": m.imsi}, {"$push": {"slice.0.session": otra}})
    m.registrar()
    m.sube(m.proteger(2, m.valida(b"\x02\x09\xd0\x11\x28\x08\x07segunda")))
    d, o = m.espera("ACTIVAR")
    ebi = d[0] >> 4
    dir_ = [x for x in o._content if x._name == "PDNAddr"][0].to_bytes()
    ip = socket.inet_ntoa(dir_[2:6])
    print("    segunda conexion: EBI", ebi, ip)
    m.sube(m.proteger(2, bytes([ebi << 4 | 2, 0, 0xc2])))
    time.sleep(.3)
    p = ping(ip, "10.45.0.1", 84, 1)
    m.sube(m.proteger(2, m.datos(p, ebi=ebi)))
    m.vuelve(p)
    m.eco()
    m.reposo()
    p = ping(ip, "10.45.0.1", 84, 2)
    m.inicial(m.cpsr(m.datos(p, ebi=ebi)))
    m.espera("SERVICE ACCEPT")
    m.vuelve(p)
    m.eco()
    m.sube(m.proteger(2, m.valida(bytes([2, 0x0a, 0xd2, ebi]))))
    d, o = m.espera("DESACTIVAR")
    m.sube(m.proteger(2, bytes([ebi << 4 | 2, 0, 0xce])))
    time.sleep(.3)
    m.eco()
    m.sube(m.proteger(2, m.datos(ping(ip, "10.45.0.1", 84, 3), ebi=ebi)))
    m.espera("ESM STATUS")
    # Y pedida al volver de reposo
    m.reposo()
    m.inicial(m.cpsr())
    m.espera("SERVICE ACCEPT")
    m.sube(m.proteger(2, b"\x02\x0c\xd0\x11\x28\x08\x07segunda"))
    d, o = m.espera("ACTIVAR")
    m.sube(m.proteger(2, bytes([d[0], 0, 0xc2])))
    time.sleep(.3)
    m.eco()


def dentro(a):
    """En el contenedor de las pruebas, que comparte la red con el núcleo"""
    a.gtpu = not a.sin_gtpu
    random.seed(a.semilla)
    mal = 0
    for n in a.pruebas:
        t = time.time()
        try:
            globals()["p_" + n](a)
            print("bien  %s (%.1f s)" % (n, time.time() - t), flush=True)
        except Exception as x:
            mal += 1
            pila = [f for f in traceback.extract_tb(x.__traceback__) if f.filename == __file__]
            print("MAL   %s: %s: %s" % (n, type(x).__name__, x))
            print("      " + " < ".join("%s:%d %s" % (f.name, f.lineno, f.line[:90]) for f in reversed(pila)), flush=True)
    return mal


def docker(*orden, **mas):
    return subprocess.run(["docker", *orden], capture_output=True, text=True, **mas)


def caso(a, nombre, eea, pruebas, semilla=1):
    """Una red nueva y, en ella, unas pruebas. Devuelve lo que han dicho y si algo ha fallado"""
    dir_, red = os.path.join(a.salida, nombre), "banco-%d-%s" % (os.getpid(), nombre)
    os.makedirs(dir_)
    with open(RAIZ + "/docker/nucleo/nucleo.yaml", encoding="utf-8") as f:
        conf = f.read()
    if eea:
        conf = conf.replace("ciphering_order : [ EEA0, EEA1, EEA2 ]", "ciphering_order : [ EEA2, EEA1, EEA0 ]")
    if a.sin_gtpu:
        conf = re.sub(r"(?<=\nmme:\n)(.*?)  gtpu:.*?(?=\n  \w)\n", r"\1", conf, count=1, flags=re.S)
    with open(dir_ + "/nucleo.yaml", "w", encoding="utf-8") as f:
        f.write(conf)
    try:
        r = docker("run", "-d", "--init", "--name", red, "--network", "none", "--cap-add", "NET_ADMIN", "--device", "/dev/net/tun",
                   "-e", "ASAN_OPTIONS=log_path=/captura/asan:detect_leaks=0:use_sigaltstack=0:halt_on_error=0",
                   "-v", dir_ + "/nucleo.yaml:/nucleo/nucleo.yaml:ro", "-v", dir_ + ":/captura", a.imagen)
        fin = time.time() + 30
        while not r.returncode and not os.path.exists(dir_ + "/nucleo.listo") and time.time() < fin:
            time.sleep(.1)
        if not os.path.exists(dir_ + "/nucleo.listo"):
            return "MAL   la red no arranca: " + (r.stderr or docker("logs", red).stderr).strip()[-300:], True
        r = docker("run", "--rm", "--network", "container:" + red, "-e", "BANCO_DENTRO=1", "-v", os.path.abspath(__file__) + ":/banco.py:ro",
                   a.herramientas, "timeout", "200", "python", "-I", "/banco.py", "-", "-", *pruebas, "--eea", str(eea), "--semilla", str(semilla),
                   "--segundos", str(a.segundos), "--ritmo", str(a.ritmo), *(["--sin-gtpu"] if a.sin_gtpu else []))
        dicho, mal = [(r.stdout + r.stderr).rstrip()], r.returncode != 0
        time.sleep(.5)
        if docker("inspect", "-f", "{{.State.Running}}", red).stdout.strip() != "true":
            dicho.append("MAL   ha caído un programa del núcleo")
    finally:
        docker("stop", "-t", "3", red)
        docker("rm", red)
    registro = "".join(open(dir_ + "/" + n, encoding="utf-8", errors="replace").read() for n in os.listdir(dir_)
                       if n.endswith(".log") and n != "mongo.log")  # ese es solo de root
    if n := registro.count("Request Duplicated"):
        dicho.append("MAL   %d peticiones al SGW sin respuesta" % n)
    dicho += ["MAL   AddressSanitizer: " + n for n in os.listdir(dir_) if n.startswith("asan")]
    dicho += ["      " + x for x in re.findall(r".*(?:FATAL|[Aa]ssert).*", registro)[:5]]
    return "\n".join(dicho), mal or len(dicho) > 1


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("imagen")
    p.add_argument("salida")
    p.add_argument("pruebas", nargs="*", help="todas menos apagado, si no se dice")
    p.add_argument("--eea", type=int, choices=(0, 2), help="cifrado; sin decirlo, los dos")
    p.add_argument("--sin-gtpu", action="store_true", help="el MME sin mme.gtpu")
    p.add_argument("--azar", type=int, default=8, help="cuántas veces la prueba azar (8)")
    p.add_argument("--segundos", type=float, default=40, help="lo que dura cada azar (40)")
    p.add_argument("--semilla", type=int, default=1)
    p.add_argument("--ritmo", type=float, default=.01, help="segundos entre mensajes al azar (0.01); con AddressSanitizer, 0.03")
    p.add_argument("--a-la-vez", type=int, default=16)
    p.add_argument("--herramientas", default="nextgenbiot/banco-nucleo", help="imagen con pycrate; si no está, se construye")
    a = p.parse_args()
    if DENTRO:
        return dentro(a)
    a.salida = os.path.abspath(a.salida)
    if os.path.isdir(a.salida) and os.listdir(a.salida):
        sys.exit(a.salida + " no está vacía: otra carpeta")
    if docker("image", "inspect", a.herramientas).returncode:
        r = docker("build", "-t", a.herramientas, "-f", RAIZ + "/docker/nucleo/banco.Dockerfile", RAIZ + "/docker/nucleo")
        if r.returncode:
            sys.exit(r.stderr[-2000:])
    grupos = [["registro", "aviso", "suyo", "soltar", "psm", "tau"], ["malos", "desconocido", "repetido"], ["cortos"], ["pdn", "lte", "gtpu"]]
    if a.sin_gtpu:
        grupos = [["apagado", "lte"]]
    if a.pruebas:
        grupos = [[n for n in a.pruebas if n != "azar"]] if a.pruebas != ["azar"] else []
    casos = [("%s-eea%d" % (g[0], e), e, g) for g in grupos for e in ((0, 2) if a.eea is None else (a.eea,))]
    if not a.sin_gtpu and (not a.pruebas or "azar" in a.pruebas):
        casos += [("azar%d" % s, 2 * (s % 2) if a.eea is None else a.eea, ["azar"], s) for s in range(a.semilla, a.semilla + a.azar)]
    fallan, antes = 0, time.time()
    with ThreadPoolExecutor(a.a_la_vez) as ex:
        for c, (dicho, mal) in zip(casos, ex.map(lambda c: caso(a, *c), casos)):
            print("== %s\n%s" % (c[0], dicho), flush=True)
            fallan += mal
    print("%s; %.0f s" % ("todo bien" if not fallan else "FALLAN %d de %d" % (fallan, len(casos)), time.time() - antes))
    return bool(fallan)


if __name__ == "__main__":
    sys.exit(main())
