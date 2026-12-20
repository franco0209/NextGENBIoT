#!/usr/bin/env python3
"""E2 de nextGeNBIot: genera enb/CMakeLists.txt, la construcción mínima del eNB NB-IoT.

Uso: e2_generar_cmake.py DIR_REFERENCIA ARBOL > enb/CMakeLists.txt

DIR_REFERENCIA es lo que exporta tools/exportar_compilacion.sh de una imagen compilada con el CMake de OAI
(compile_commands.json, los link.txt y usados.txt). Para E2 es el árbol actual compilado con el CMake viejo
(oraculo/base-e2), no 8bb4c94: así las fuentes coinciden y los objetos se pueden comparar uno a uno. ARBOL es enb/. El CMake resultante reproduce la compilación de referencia (build_oai --eNB -x -w USRP):
- las mismas fuentes escritas a mano en cada biblioteca, y el ASN.1 generado con los mismos scripts de OAI;
- las mismas macros, las mismas opciones y el mismo orden de directorios de cabeceras (solo los que aportan algo);
- la misma línea de enlace.
Se comprueba objeto por objeto con tools/e2_comparar_objetos.py. No se generan X2AP, FlexRAN, oaisim, simuladores,
UE ni las otras tarjetas de radio: no entran en lte-softmodem.
"""
import json
import os
import re
import shlex
import sys

RAIZ = "/opt/oai/"
BUILD = RAIZ + "cmake_targets/lte_build_oai/build/"
CIERRE = ["RRC_LIB", "S1AP_LIB", "S1AP_ENB", "GTPV1U", "SECU_CN", "SECU_OSA", "UTIL", "HASHTABLE", "SCTP_CLIENT", "UDP",
          "SCHED_LIB", "PHY", "LFDS", "L2", "LIB_NAS_UE", "ITTI", "LFDS7"]


_PARTIDOS = {}


def partido(c):
    clave = id(c)
    if clave not in _PARTIDOS:
        _PARTIDOS[clave] = shlex.split(c["command"])
    return _PARTIDOS[clave]


def linea(cc, objetivo):
    for c in cc:
        w = partido(c)
        if any(x.endswith(".o") and ("CMakeFiles/%s.dir/" % objetivo) in x for x in w):
            resto, saltar = [], False
            for x in w[1:]:
                if saltar:
                    saltar = False
                    continue
                if x in ("-o", "-c"):
                    saltar = True
                    continue
                resto.append(x)
            return resto
    raise SystemExit("sin línea de compilación para " + objetivo)


def fuentes(cc, objetivo):
    r = []
    for c in cc:
        w = partido(c)
        if any(x.endswith(".o") and ("CMakeFiles/%s.dir/" % objetivo) in x for x in w):
            r.append(c["file"])
    return r


def unico(seq):
    vistos, r = set(), []
    for x in seq:
        if x not in vistos:
            vistos.add(x)
            r.append(x)
    return r


def cmake_ruta(p):
    if p.startswith(BUILD + "CMakeFiles"):
        return "${GEN}" + p[len(BUILD + "CMakeFiles"):]
    if p.startswith(RAIZ):
        return "${OAI}/" + p[len(RAIZ):]
    return p


def cmake_def(d):
    # -DNOMBRE o -DNOMBRE=valor (con comillas escapadas para CMake)
    return '"%s"' % d[2:].replace("\\", "\\\\").replace('"', '\\"')


def main():
    ref, arbol = sys.argv[1], sys.argv[2]
    cc = json.load(open(os.path.join(ref, "build", "compile_commands.json")))
    usados = set(open(os.path.join(ref, "usados.txt")).read().split())

    c_linea = linea(cc, "PHY")
    for t in CIERRE + ["lte-softmodem"]:
        l = linea(cc, t)
        extra = [x for x in l if x not in c_linea]
        if t == "RRC_LIB":
            assert extra == ["-w"], (t, extra)
        else:
            assert l == c_linea, (t, extra, [x for x in c_linea if x not in l])
    cxx_linea = linea(cc, "oai_usrpdevif")

    opciones = [x for x in c_linea if not x.startswith(("-D", "-I"))]
    defs = unico(x for x in c_linea if x.startswith("-D"))
    cxx_defs = unico(x for x in cxx_linea if x.startswith("-D"))
    cxx_opciones = [x for x in cxx_linea if not x.startswith(("-D", "-I"))]

    # Directorios de cabeceras: el mismo orden, solo los generados o los que aportan algún archivo usado.
    incs = []
    for x in c_linea:
        if not x.startswith("-I"):
            continue
        d = x[2:]
        if d.startswith(BUILD):
            if d.rstrip("/").endswith(("Rel14", "R10.5", "CMakeFiles")):
                incs.append(d)
            continue
        if d.startswith(RAIZ) or d == RAIZ.rstrip("/"):
            # Una cabecera puede encontrarse a través de un directorio padre (#include "PHY/defs.h" con -Iopenair1):
            # se conserva todo directorio que contenga algún archivo usado, a cualquier profundidad.
            rel = d[len(RAIZ):].rstrip("/") if d.startswith(RAIZ) else ""
            pref = rel + "/" if rel else ""
            if any(u.startswith(pref) for u in usados):
                incs.append(d)
            continue
        if os.path.isdir(d) or d.startswith("/usr/"):
            incs.append(d)   # del sistema (libxml2, atlas, X11, pgm): se conservan tal cual
    assert incs == unico(incs)

    # Fuentes escritas a mano por biblioteca (lo generado se recoge con GLOB, como en OAI).
    manos = {}
    for t in CIERRE + ["lte-softmodem"]:
        fs = [f for f in fuentes(cc, t) if not f.startswith(BUILD)]
        manos[t] = fs

    # Enlace de lte-softmodem (sin los .o, que son las fuentes propias).
    link = open(os.path.join(ref, "build", "CMakeFiles", "lte-softmodem.dir", "link.txt")).read().split()
    i = link.index("-Wl,--end-group")
    externas = [x for x in link[i + 1:]]
    antes = link[link.index("-o") + 2:link.index("-Wl,--start-group")]
    grupo = [re.sub(r"^lib(.*)\.a$", r"\1", x) for x in link[link.index("-Wl,--start-group") + 1:i]]
    assert sorted(grupo) == sorted(CIERRE), grupo
    uhd = open(os.path.join(ref, "build", "CMakeFiles", "oai_usrpdevif.dir", "link.txt")).read().split()
    assert "-luhd" in uhd

    o = []
    w = o.append
    w("# nextGeNBIot E2: construcción mínima del eNB NB-IoT. Sustituye a cmake_targets/CMakeLists.txt y a build_oai.")
    w("# GENERADO por tools/e2_generar_cmake.py a partir de la compilación de referencia de 8bb4c94 (build_oai --eNB -x")
    w("# -w USRP): mismas fuentes, macros, opciones, orden de cabeceras y enlace. Comprobado objeto por objeto con")
    w("# tools/e2_comparar_objetos.py. Para cambiar la construcción, editar este archivo (ya no hace falta regenerarlo).")
    w("#")
    w("# Uso, desde un directorio de compilación (el de referencia es cmake_targets/lte_build_oai/build):")
    w("#   cmake -DCMAKE_BUILD_TYPE=RelWithDebInfo <enb> && make lte-softmodem oai_usrpdevif")
    w("# Requiere asn1c de Eurecom (224dc1f), castxml, python3 (o python), libconfig, libssl, nettle, libsctp, libxml2,")
    w("# libforms (xforms) y UHD.")
    w("cmake_minimum_required(VERSION 3.5)")
    w("project(nextgenbiot_enb C CXX)")
    w("")
    w("set(OAI ${CMAKE_CURRENT_SOURCE_DIR})")
    w("set(GEN ${CMAKE_BINARY_DIR}/CMakeFiles)   # mismo lugar que OAI: no cambian las rutas de lo generado")
    w("set(CMAKE_EXPORT_COMPILE_COMMANDS ON)")
    w("if(NOT CMAKE_BUILD_TYPE)")
    w("  set(CMAKE_BUILD_TYPE RelWithDebInfo)")
    w("endif()")
    w("find_package(PythonInterp REQUIRED)")
    w("")
    w("# ---------------------------------------------------------------- opciones (idénticas a la referencia)")
    flags_c = " ".join(x for x in opciones if x not in ("-g", "-O2"))
    w('set(CMAKE_C_FLAGS "%s")' % flags_c)
    w('set(CMAKE_C_FLAGS_RELWITHDEBINFO "-g -O2")')
    w("# Opciones extra para compiladores nuevos (E3), p. ej. -DNB_C_EXTRA=-fcommon con gcc >= 10. Vacío = como la referencia.")
    w('set(NB_C_EXTRA "" CACHE STRING "opciones C extra")')
    w("if(NB_C_EXTRA)")
    w('  set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} ${NB_C_EXTRA}")')
    w("endif()")
    w('set(CMAKE_CXX_FLAGS "%s")' % " ".join(x for x in cxx_opciones if x not in ("-O2", "-g", "-fPIC")))
    w('set(CMAKE_CXX_FLAGS_RELWITHDEBINFO "-O2 -g")')
    w("set(NB_DEFINICIONES")
    for d in defs:
        w("  %s" % cmake_def(d))
    w(")")
    w("set(NB_CABECERAS")
    for d in incs:
        w("  %s" % cmake_ruta(d))
    w(")")
    w("")
    w("# ---------------------------------------------------------------- ASN.1 generado (mismos scripts que OAI)")
    w("set(GEN_ASN1 ${OAI}/cmake_targets/tools/generate_asn1)")
    w("set(FIX_ASN1 ${CMAKE_COMMAND} -E env OPENAIR_DIR=${OAI} ${OAI}/cmake_targets/tools/fix_asn1)")
    w("set(RRC_GRAMATICA ${OAI}/openair2/RRC/LITE/MESSAGES/asn1c/ASN1_files/RRC-e30.asn)")
    w("set(RRC_DIR ${GEN}/Rel14)")
    w("set(S1AP_ASN ${OAI}/openair3/S1AP/MESSAGES/ASN1/R10.5)")
    w("set(S1AP_DIR ${GEN}/R10.5)")
    w("function(nb_ejecutar)")
    w("  execute_process(COMMAND ${ARGN} RESULT_VARIABLE r)")
    w("  if(NOT r EQUAL 0)")
    w('    message(FATAL_ERROR "falló: ${ARGN}")')
    w("  endif()")
    w("endfunction()")
    w("nb_ejecutar(${GEN_ASN1} ${RRC_DIR} ${RRC_GRAMATICA})")
    w("nb_ejecutar(${FIX_ASN1} ${RRC_DIR} RRC Rel14)")
    w("nb_ejecutar(${GEN_ASN1} ${S1AP_DIR} ${S1AP_ASN}/S1AP-CommonDataTypes.asn ${S1AP_ASN}/S1AP-Constants.asn")
    w("                         ${S1AP_ASN}/S1AP-IEs.asn ${S1AP_ASN}/S1AP-PDU.asn)")
    w("nb_ejecutar(${PYTHON_EXECUTABLE} ${OAI}/openair3/S1AP/MESSAGES/ASN1/asn1tostruct.py")
    w("            -f${S1AP_ASN}/S1AP-PDU-Contents.asn -o${S1AP_DIR})")
    w("nb_ejecutar(${FIX_ASN1} ${S1AP_DIR} S1AP R10)")
    w("file(GLOB RRC_GENERADO ${RRC_DIR}/*.c)")
    w("file(GLOB S1AP_GENERADO ${S1AP_DIR}/*.c)")
    w("")
    w("# messages_xml.h: descripción de los mensajes ITTI para su volcado de depuración (castxml, como en OAI).")
    w('set(ITTI_OPCIONES "-std=gnu89")')
    w("foreach(d ${NB_DEFINICIONES})")
    w('  list(APPEND ITTI_OPCIONES "-D${d}")')
    w("endforeach()")
    w("foreach(d ${NB_CABECERAS})")
    w('  list(APPEND ITTI_OPCIONES "-I${d}")')
    w("endforeach()")
    w("find_program(GCCXML gccxml)")
    w("if(GCCXML)")
    w("  set(XML_ORDEN ${GCCXML} ${ITTI_OPCIONES} -fxml=${GEN}/messages.xml ${OAI}/common/utils/itti/intertask_interface_types.h)")
    w("else()")
    w("  set(XML_ORDEN castxml --castxml-gccxml ${ITTI_OPCIONES} ${OAI}/common/utils/itti/intertask_interface_types.h")
    w("      -o ${GEN}/messages.xml)")
    w("endif()")
    w("add_custom_command(OUTPUT ${GEN}/messages.xml COMMAND ${XML_ORDEN}")
    w("  DEPENDS ${S1AP_DIR}/s1ap_ies_defs.h ${RRC_DIR}/asn1_constants.h)")
    w("add_custom_command(OUTPUT ${GEN}/messages_xml.h")
    w("  COMMAND sed -e 's/ *//' -e 's/\\\"/\\\\\\\\\\\"/g' -e 's/^/\\\"/' -e 's/$$/\\\\\\\\n\\\"/' ${GEN}/messages.xml > ${GEN}/messages_xml.h")
    w("  DEPENDS ${GEN}/messages.xml)")
    w("")
    w("# ---------------------------------------------------------------- bibliotecas")
    w("function(nb_biblioteca nombre)")
    w("  add_library(${nombre} STATIC ${ARGN})")
    w("  target_compile_definitions(${nombre} PRIVATE ${NB_DEFINICIONES})")
    w("  target_include_directories(${nombre} PRIVATE ${NB_CABECERAS})")
    w("endfunction()")
    w("")
    for t in CIERRE:
        lista = [cmake_ruta(f) for f in manos[t]]
        if t == "RRC_LIB":
            lista = ["${RRC_GENERADO}"] + lista
        if t == "S1AP_LIB":
            lista = ["${S1AP_GENERADO}"] + lista
        w("nb_biblioteca(%s" % t)
        for f in lista:
            w("  %s" % f)
        w(")")
    w("set_source_files_properties(${RRC_GENERADO} ${OAI}/openair2/RRC/LITE/MESSAGES/asn1_msg.c")
    w("  ${OAI}/openair2/RRC/LITE/MESSAGES/asn1_msg_NB_IoT.c PROPERTIES COMPILE_FLAGS -w)  # como OAI")
    w("")
    w("# ---------------------------------------------------------------- lte-softmodem")
    w("add_executable(lte-softmodem ${GEN}/messages_xml.h")
    for f in manos["lte-softmodem"]:
        w("  %s" % cmake_ruta(f))
    w(")")
    w("target_compile_definitions(lte-softmodem PRIVATE ${NB_DEFINICIONES})")
    w("target_include_directories(lte-softmodem PRIVATE ${NB_CABECERAS})")
    # rpath hacia el directorio de compilación: lte-softmodem carga la radio con dlopen("liboai_device.so").
    rpath = [x for x in link[:link.index("-o")] if x.startswith("-Wl,")]
    assert rpath == ["-Wl,-rpath", "-Wl," + BUILD.rstrip("/")], rpath
    w('set_target_properties(lte-softmodem PROPERTIES LINK_FLAGS "-Wl,-rpath -Wl,${CMAKE_BINARY_DIR} %s")' % " ".join(antes))
    w("target_link_libraries(lte-softmodem")
    w("  -Wl,--start-group %s -Wl,--end-group" % " ".join(grupo))
    w("  %s)" % " ".join(externas))
    w("")
    w("# ---------------------------------------------------------------- controlador del USRP (dlopen liboai_device.so)")
    w("add_library(oai_usrpdevif MODULE ${OAI}/targets/ARCH/USRP/USERSPACE/LIB/usrp_lib.cpp)")
    w("target_compile_definitions(oai_usrpdevif PRIVATE")
    for d in cxx_defs:
        if d != "-Doai_usrpdevif_EXPORTS":
            w("  %s" % cmake_def(d))
    w(")")
    w("target_include_directories(oai_usrpdevif PRIVATE ${NB_CABECERAS})")
    w("target_link_libraries(oai_usrpdevif uhd)")
    w("set_target_properties(oai_usrpdevif PROPERTIES PREFIX lib)")
    w("")
    w("# ---------------------------------------------------------------- pruebas sin radio del fork")
    w("add_executable(narrowcast_sib1 EXCLUDE_FROM_ALL ${OAI}/tests/narrowcast/sib1.c ${OAI}/common/utils/nb_ajustes.c")
    w("  ${OAI}/openair2/RRC/LITE/MESSAGES/asn1_msg_NB_IoT.c)")
    w("target_compile_definitions(narrowcast_sib1 PRIVATE ${NB_DEFINICIONES})")
    w("target_include_directories(narrowcast_sib1 PRIVATE ${NB_CABECERAS})")
    w("set_target_properties(narrowcast_sib1 PROPERTIES COMPILE_FLAGS \"-UNDEBUG -ffunction-sections -fdata-sections\"")
    w("  LINK_FLAGS \"-Wl,--no-export-dynamic,--gc-sections\")")
    w("target_link_libraries(narrowcast_sib1 RRC_LIB m)")
    print("\n".join(o))


if __name__ == "__main__":
    main()
