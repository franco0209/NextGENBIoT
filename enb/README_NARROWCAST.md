# OAI develop-nb-iot, versión modificada para Narrowcast-NB

No es una versión oficial de OpenAirInterface. Deriva de `develop-nb-iot`, commit `677bbab27b0d1d3ca0ad54e7c32748dc64a0a690`
(https://gitlab.eurecom.fr/oai/openairinterface5g.git), importado sin historial. Cada cambio es un commit (`git log`) y cada
archivo modificado lo indica en su cabecera. Licencia: OAI Public License V1.0 (`LICENSE`, `NOTICE.txt`).

## Pruebas sin radio

Desde la raíz del repositorio, con Python 3.5 o posterior, GCC y G++:

```bash
python3 tests/narrowcast/run.py
```

Esta prueba comprueba la actualización de MIB y SIB1 con codificadores simulados y la lectura de bloques X300 con un flujo UHD simulado.

Para verificar los bytes de SIB1 con el codificador y el decodificador ASN.1 de OAI, usa un árbol de compilación del eNB ya configurado para Rel14 con ITTI. Desde la raíz de esa misma copia:

```bash
. ./oaienv
cd cmake_targets/lte_build_oai/build
cmake .. && make -j4 narrowcast_sib1 && ./narrowcast_sib1
```

La prueba contrasta el TAC, la identidad de celda, la banda, los bits altos del H-SFN y los MNC 07 y 007 con los valores de dos configuraciones RRC. El objetivo es opcional y no arranca el eNB. Para validar la señal transmitida hace falta una prueba aparte con un receptor independiente.
