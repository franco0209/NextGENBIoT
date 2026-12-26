# Pruebas del eNB NB-IoT

Se lanzan con `nb/pruebas/todas.sh sib1 lector exactitud bajada planificador x300` desde la carpeta donde está compilado el eNB. `lector` (`x300.cpp`) prueba la lectura del X300 con un flujo UHD simulado y solo necesita G++.

## Información de sistema

`sib1.c` (objetivo `narrowcast_sib1`) codifica el MIB, el SIB1 y el SIB2/3 de 20 000 configuraciones, los descodifica y compara cada campo. La configuración de campo tiene que dar los mismos bytes que daba el codificador de OAI.

## Exactitud de las rutas aceleradas

`python3 tests/narrowcast/exactitud.py` (nextGeNBIot, E6a) necesita gcc y una CPU con AVX2. Compara el detector NPRACH y la redemodulación del Msg3 con las versiones que salieron al aire el 16-12-2026, guardadas en `referencia/`. Exige los mismos resultados bit a bit, también en los intermedios en coma flotante, y mide el tiempo de cada una. Si un cambio hace fallar esta prueba, cambia lo que el eNB decide con la señal recibida y hay que validarlo con grabaciones reales.

## Bajada propia

`python3 tests/narrowcast/bajada.py` (nextGeNBIot, E8) necesita g++ 10 o posterior y tarda unos segundos. Barre todas las celdas posibles con `nb/phy/dl`: los 504 PCI, los seis anchos de banda, todos los PRB ancla, los cuatro modos de operación y bloques al azar. Compara las huellas con `bajada_huellas.txt`, que se grabaron al comparar bit a bit con las funciones de OAI enlazadas (`bajada_oai.c`, hasta `e43af8e`). Cada grupo tiene su propia semilla y se ejecutan en paralelo. Si falla, cambió lo que emite el eNB.

## Época del X300

Compilar la prueba adicional en un entorno con las cabeceras y la biblioteca de UHD. No abre dispositivos.

```bash
g++ -std=c++11 -O2 -Wall -Werror tests/narrowcast/x300_start.cpp -luhd -o /tmp/test-x300-start
/tmp/test-x300-start
```

El X300 se inicia en la muestra entera más cercana al instante solicitado. Para 7,68 MS/s y un reloj maestro de 184,32 MHz hay 24 fases posibles. Una época situada a media muestra puede hacer que la conversión por fragmentos redondee a tiempos alternos. La prueba recorre cada fase para las cuatro tasas configuradas, con dos tamaños de paquete y 60000 subtramas por combinación. Usa la aritmética de UHD. La alineación ocurre antes de iniciar el flujo. Los tiempos recibidos, las comprobaciones de continuidad y el tratamiento de errores de recepción se mantienen intactos.
