# Pruebas del eNB NB-IoT

Ejecutar `python3 tests/narrowcast/run.py` con GCC y G++. El banco verifica los accesos RRC, la inicialización de la petición MAC a PHY, la selección del margen de transmisión y la lectura de bloques UHD con dobles. La prueba ASN.1 de SIB1 requiere el ejecutable narrowcast_sib1 de la compilación de OAI.

## Exactitud de las rutas aceleradas

`python3 tests/narrowcast/exactitud.py` (nextGeNBIot, E6a) necesita gcc y una CPU con AVX2. Compara el detector NPRACH, la redemodulación del Msg3 y la escala del transmisor con las versiones que salieron al aire el 16-12-2026, guardadas en `referencia/`. Exige los mismos resultados bit a bit, también en los intermedios en coma flotante, y mide el tiempo de cada una. Si un cambio hace fallar esta prueba, cambia lo que el eNB decide con la señal recibida y hay que validarlo con grabaciones reales.

## Bajada propia

`python3 tests/narrowcast/bajada.py` (nextGeNBIot, E8) necesita g++ 10 o posterior y tarda unos segundos. Barre todas las celdas posibles con `nb/phy/dl`: los 504 PCI, los seis anchos de banda, todos los PRB ancla, los cuatro modos de operación y bloques al azar. Compara las huellas con `bajada_huellas.txt`, que se grabaron al comparar bit a bit con las funciones de OAI enlazadas (`bajada_oai.c`, hasta `0a115ae`). Cada grupo tiene su propia semilla y se ejecutan en paralelo. Si falla, cambió lo que emite el eNB.

## Entrega anticipada de la subtrama preparada

La opción experimental `OAI_NB_TX4=1` se lee al iniciar la recepción. En FDD de un hilo con proc_tx_full, la subtrama n+4 ya fue modulada cuando se entra de nuevo en rx_rf. La opción selecciona esa posición en el búfer circular y usa la misma distancia para la marca temporal del envío. Se omite la posición inicial n+3 previa al primer bloque preparado. No cambia la programación de MAC ni se añade una subtrama al tiempo de emisión de los bloques comunes.

El valor por defecto conserva la distancia de tres subtramas en el camino de un hilo. Los demás valores de la variable, TDD y las rutas que no usan proc_tx_full mantienen el comportamiento anterior. La ruta multihilo conserva dos subtramas. El registro de arranque indica la distancia elegida mediante RF TX lead.

Para comparar versiones sin radio, capturar pares de marca temporal y huella de las muestras en la función de escritura del dispositivo simulado. Verificar la continuidad de las marcas, descartar los extremos que no se solapan y comparar las huellas para cada marca común. Un arranque correcto no acredita registro físico.

## Época del X300

Compilar la prueba adicional en un entorno con las cabeceras y la biblioteca de UHD. No abre dispositivos.

```bash
g++ -std=c++11 -O2 -Wall -Werror tests/narrowcast/x300_start.cpp -luhd -o /tmp/test-x300-start
/tmp/test-x300-start
```

El X300 se inicia en la muestra entera más cercana al instante solicitado. Para 7,68 MS/s y un reloj maestro de 184,32 MHz hay 24 fases posibles. Una época situada a media muestra puede hacer que la conversión por fragmentos redondee a tiempos alternos. La prueba recorre cada fase para las cuatro tasas configuradas, con dos tamaños de paquete y 60000 subtramas por combinación. Usa la aritmética de UHD. La alineación ocurre antes de iniciar el flujo. Los tiempos recibidos, las comprobaciones de continuidad y el tratamiento de errores de recepción se mantienen intactos.
