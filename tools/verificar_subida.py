"""Valida el banco de señal limpia para los receptores NPUSCH, el nuevo a los dos ritmos."""
import csv
import sys


def verificar(escenarios, resultados):
    pendientes = {}
    for linea in escenarios:
        campos = linea.split("#", 1)[0].split()
        if not campos:
            continue
        for receptor in ("heredado", "nuevo", "nuevo-1920"):
            pendientes[campos[0], receptor] = int(campos[13])
    if not pendientes:
        raise ValueError("Banco vacío")
    for fila in csv.DictReader(resultados):
        clave = fila["escenario"], fila["receptor"]
        if clave not in pendientes:
            raise ValueError(f"Resultado inesperado o repetido para {clave}")
        if (int(fila["bloques"]) != pendientes.pop(clave)
                or int(fila["fallos"]) or int(fila["falsos"])):
            raise ValueError(f"Subida incorrecta en {fila}")
    if pendientes:
        raise ValueError(f"Faltan resultados de {list(pendientes)}")


if __name__ == "__main__":
    with open(sys.argv[1], encoding="utf-8") as escenarios, open(sys.argv[2], encoding="utf-8") as resultados:
        verificar(escenarios, resultados)
    print("Subida limpia PASS")
