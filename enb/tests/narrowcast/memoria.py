"""Ejecutar desde el directorio de compilación tras construir lte-softmodem."""
from pathlib import Path
import json
import shlex
import subprocess
import tempfile

source = Path(__file__).resolve().with_suffix(".c")
link = shlex.split(Path("CMakeFiles/lte-softmodem.dir/link.txt").read_text())
with tempfile.TemporaryDirectory() as tmp:
    obj = str(Path(tmp) / "memoria.o")
    exe = str(Path(tmp) / "memoria")
    commands = json.loads(Path("compile_commands.json").read_text())
    flags = next(shlex.split(c["command"]) for c in commands if c["file"].endswith("/mem_block.c"))
    includes = [arg for arg in flags if arg.startswith(("-I", "-D", "-m"))]
    subprocess.run(["gcc", "-std=gnu99", "-fcommon", *includes,
                    "-c", str(source), "-o", obj], check=True)
    link = [arg for arg in link if not arg.startswith("-Wl,-Map=")]
    link[link.index("-o") + 1] = exe
    subprocess.run(link[:1] + ["-Wl,--wrap=main", obj] + link[1:], check=True)
    subprocess.run([exe], check=True)
print("Memoria PASS")
