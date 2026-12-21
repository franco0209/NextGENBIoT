#!/usr/bin/env python3
"""Pruebas sin OAI de la radio falsa de captura y del comparador DL (tools/).

Ejecutar desde la raíz del proyecto: python3 tests/test_herramientas.py
Requiere gcc y numpy.
"""
import io
import os
import subprocess
import sys
import tempfile
import unittest

RAIZ = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
RADIO = os.path.join(RAIZ, "tools", "radio-falsa")
COMPARAR = os.path.join(RAIZ, "tools", "comparar_dl.py")
CABECERAS = os.path.join(RAIZ, "enb", "targets", "ARCH", "COMMON")


sys.path.insert(0, os.path.join(RAIZ, "tools"))
from verificar_subida import verificar
from comparar_tasas import comparar


class ComparacionTasas(unittest.TestCase):
    def test_tono_y_errores(self):
        import numpy as np
        from pathlib import Path

        with tempfile.TemporaryDirectory() as tmp:
            ref, nueva = Path(tmp) / "25", Path(tmp) / "6"
            for ruta, fft, tono in ((ref, 512, 115), (nueva, 128, 25)):
                ruta.mkdir()
                n = 15 * fft
                (ruta / "iq.idx").write_text(f"0 {n}\n")
                x = 1000 * np.exp(2j * np.pi * tono * np.arange(n) / fft)
                iq = np.rint(np.column_stack((x.real, x.imag))).astype("<i2")
                iq.tofile(ruta / "iq.raw")
            self.assertTrue(comparar(ref, nueva))
            for error in (2 * iq, -iq):
                error.tofile(nueva / "iq.raw")
                self.assertFalse(comparar(ref, nueva))
            (nueva / "iq.idx").write_text("1920 1920\n")
            with self.assertRaises(ValueError):
                comparar(ref, nueva)


class PruebaSubida(unittest.TestCase):
    def test_resultados(self):
        escenario = "msg3 1 1 2 0 0 0 0 -1 30 40 40 1 40 1"
        cabecera = "escenario,receptor,bloques,fallos,falsos\n"
        viejo = "msg3,heredado,40,0,0\n"
        nuevo = "msg3,nuevo,40,0,0\n"
        otro = "msg3,nuevo-1920,40,0,0\n"
        verificar([escenario], io.StringIO(cabecera + viejo + nuevo + otro))
        for fila in ("", viejo, nuevo + nuevo, nuevo, "msg3,nuevo,39,0,0",
                     "msg3,nuevo,40,1,0", "msg3,nuevo,40,0,1"):
            with self.subTest(fila=fila), self.assertRaises(ValueError):
                verificar([escenario], io.StringIO(cabecera + viejo + fila))


class PruebaCaptura(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.tmp = tempfile.TemporaryDirectory()
        cls.binario = os.path.join(cls.tmp.name, "prueba_captura")
        subprocess.run(
            ["gcc", "-std=gnu99", "-O2", "-Wall", "-Wextra", "-Werror", "-I", CABECERAS,
             os.path.join(RADIO, "captura.c"), os.path.join(RADIO, "prueba_captura.c"), "-o", cls.binario],
            check=True)

    @classmethod
    def tearDownClass(cls):
        cls.tmp.cleanup()

    def capturar(self, nombre, variante):
        directorio = os.path.join(self.tmp.name, nombre)
        os.makedirs(directorio)
        subprocess.run([self.binario, directorio, str(variante)], check=True, capture_output=True)
        return directorio

    def comparar(self, a, b, *extra):
        return subprocess.run([sys.executable, COMPARAR, a, b, "--minimo", "4", "--min-distintas", "2", *extra],
                              capture_output=True, text=True)

    def test_huellas_y_ventana(self):
        d = self.capturar("a", 0)
        with open(os.path.join(d, "huellas.txt")) as f:
            lineas = [l.split() for l in f]
        self.assertEqual([int(l[0]) for l in lineas], [0, 7680, 15360, 23040])
        self.assertTrue(all(l[1] == "7680" and len(l[2]) == 16 for l in lineas))
        # La ventana [7680, 7680 + 15360) cubre los bloques 1 y 2 completos: 2 bloques x 7680 x 2 x 2 bytes.
        self.assertEqual(os.path.getsize(os.path.join(d, "iq.raw")), 2 * 7680 * 2 * 2)
        with open(os.path.join(d, "iq.idx")) as f:
            self.assertEqual(f.read().split(), ["7680", "7680", "15360", "7680"])

    def test_identico(self):
        r = self.comparar(self.capturar("b1", 0), self.capturar("b2", 0))
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
        self.assertIn("IDÉNTICO", r.stdout)

    def test_distinto_y_medida_iq(self):
        r = self.comparar(self.capturar("c1", 0), self.capturar("c2", 1), "--iq")
        self.assertEqual(r.returncode, 1, r.stdout + r.stderr)
        self.assertIn("distintos: 1", r.stdout)
        self.assertIn("marca 15360", r.stdout)
        self.assertIn("diferencia máxima 5 LSB", r.stdout)

    def test_trivial(self):
        # Dos capturas de solo ceros son idénticas, pero no demuestran nada: debe rechazarlas.
        r = self.comparar(self.capturar("e1", 2), self.capturar("e2", 2))
        self.assertEqual(r.returncode, 3, r.stdout + r.stderr)
        self.assertIn("0 bloques no nulos", r.stdout)
        self.assertIn("TRIVIAL", r.stdout)

    def test_insuficiente(self):
        r = subprocess.run([sys.executable, COMPARAR, self.capturar("d1", 0), self.capturar("d2", 0),
                            "--minimo", "5"], capture_output=True, text=True)
        self.assertEqual(r.returncode, 2, r.stdout + r.stderr)


class PruebaListaCompilada(unittest.TestCase):
    """lista_compilada.py con un directorio de compilación sintético."""

    def test_cierre_de_enlace(self):
        import json

        with tempfile.TemporaryDirectory() as tmp:
            build = os.path.join(tmp, "build")
            arbol = os.path.join(tmp, "arbol")
            salida = os.path.join(tmp, "salida")

            def escribir(ruta, texto=""):
                os.makedirs(os.path.dirname(ruta), exist_ok=True)
                with open(ruta, "w") as f:
                    f.write(texto)

            for rel in ["openair1/PHY/a.c", "openair1/PHY/a.h", "openair2/MAC/b.c", "openair3/OTRO/z.c",
                        "targets/RT/USER/main.c"]:
                escribir(os.path.join(arbol, rel), "x")
            cf = os.path.join(build, "CMakeFiles")
            escribir(os.path.join(cf, "lte-softmodem.dir", "link.txt"),
                     "cc main.o -o lte-softmodem libPHY.a libL2.a -lpthread\n")
            escribir(os.path.join(cf, "lte-softmodem.dir", "depend.make"),
                     "CMakeFiles/lte-softmodem.dir/main.c.o: /opt/oai/targets/RT/USER/main.c\n")
            escribir(os.path.join(cf, "PHY.dir", "link.txt"), "ar qc libPHY.a a.o\n")
            escribir(os.path.join(cf, "PHY.dir", "depend.make"),
                     "# comentario\nCMakeFiles/PHY.dir/a.c.o: /opt/oai/openair1/PHY/a.c\n"
                     "CMakeFiles/PHY.dir/a.c.o: /opt/oai/openair1/PHY/a.h\n"
                     "CMakeFiles/PHY.dir/a.c.o: /opt/oai/cmake_targets/lte_build_oai/build/asn1/gen.h\n"
                     "CMakeFiles/PHY.dir/a.c.o: /usr/include/stdio.h\n")
            escribir(os.path.join(cf, "PHY.dir", "flags.make"), "C_DEFINES = -DNB_IOT -DRel14\nC_FLAGS = -O2\n")
            escribir(os.path.join(cf, "L2.dir", "depend.make"),
                     "CMakeFiles/L2.dir/b.c.o: /opt/oai/openair2/MAC/b.c\n")
            # Un objetivo fuera del cierre: no debe contar.
            escribir(os.path.join(cf, "OTRO.dir", "depend.make"),
                     "CMakeFiles/OTRO.dir/z.c.o: /opt/oai/openair3/OTRO/z.c\n")
            escribir(os.path.join(build, "compile_commands.json"), json.dumps([
                {"directory": "/b", "file": "/opt/oai/openair3/OTRO/z.c",
                 "command": "cc -o CMakeFiles/OTRO.dir/z.c.o -c /opt/oai/openair3/OTRO/z.c"}]))

            r = subprocess.run([sys.executable, os.path.join(RAIZ, "tools", "lista_compilada.py"),
                                build, arbol, salida, "--objetivo", "lte-softmodem"],
                               capture_output=True, text=True)
            self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
            with open(os.path.join(salida, "usados.txt")) as f:
                usados = f.read().split()
            self.assertEqual(usados, ["openair1/PHY/a.c", "openair1/PHY/a.h", "openair2/MAC/b.c",
                                      "targets/RT/USER/main.c"])
            with open(os.path.join(salida, "generados.txt")) as f:
                self.assertEqual(f.read().split(), ["asn1/gen.h"])
            with open(os.path.join(salida, "definiciones.txt")) as f:
                self.assertIn("C_DEFINES = -DNB_IOT -DRel14", f.read())
            with open(os.path.join(salida, "resumen.md")) as f:
                self.assertIn("| `openair3/OTRO` | 0 | 1 |", f.read())


if __name__ == "__main__":
    unittest.main(verbosity=2)
