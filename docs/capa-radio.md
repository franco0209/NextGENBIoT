# Capa de radio propia

Sustituye al programa principal, los hilos y el bucle de radio de OAI, al modulador y a la inicialización de su capa física (23-12-2026).

**No mejora** los kbit/s, el tiempo de conexión ni el número de módems: emite lo mismo que antes, bit a bit. Sirve para poder cambiar la radio sin tocar OAI.

## Resultado

Todo sin radio, el 23-12-2026, con la construcción desde cero:

- **Bajada idéntica bit a bit** a 25 PRB (reposo, acceso, X300 simulado y dos RX OVERFLOW) y a 6 PRB (reposo y acceso).
- **Los 51 casos de la batería** a 25 y 6 PRB: con los valores de campo, con `G_CSS=4 UL_EN_NPRACH=1 UL_ADAPTATIVA=1` y con el eNB entero bajo AddressSanitizer, sin informes. Esta última se hizo en dos partes sobre la misma imagen, porque WSL se apagó a la mitad.
- **Consumo**, con una sola medida de cada versión en el PC con WSL:

| | Antes | Ahora |
|---|---|---|
| Memoria en reposo / acceso | 308 / 309 MB | 112 / 113 MB |
| CPU media por subtrama en reposo / acceso | 105 / 107 µs | 79 / 79 µs |

**Sin aclarar aquí:** con dos RX OVERFLOW a ritmo real hay transmisiones tardías en este PC. En 6 pasadas alternadas salieron 47 con esta versión y 49 con la anterior; el eNB se recuperó en todas. El tiempo real se comprueba en el PC del laboratorio.

## Piezas

| Archivo | Qué hace |
|---|---|
| `nb/radio/nb_radio.cpp` | El bucle: leer, buscar preámbulos, atender el NPUSCH, dar el turno al MAC, armar la subtrama y emitirla |
| `nb/radio/ordenes.hpp` | De las órdenes del MAC al transmisor (`nb/phy/dl`): DCI, repeticiones y bloques |
| `nb/radio/escucha.hpp` | Qué NPUSCH se escucha y con qué receptor |
| `nb/radio/ofdm.hpp`, `idft.hpp` | Modulador OFDM y su transformada, de 512 puntos (25 PRB) o 128 (6 PRB) |
| `nb/radio/nprach.h` | Detector de preámbulos, el mismo de antes bit a bit |
| `enb/targets/RT/USER/radio_nb.c` | Lo que depende del sistema: controlador, prioridad de tiempo real y registro |
| `enb/targets/RT/USER/lte-softmodem.c` | Programa principal |
| `enb/openair1/PHY/heredado_nb.c` | Envoltorio del receptor NPUSCH heredado, solo para compararlo en el campo |

Un solo hilo. En la subtrama n se lee n, el MAC decide n+4 y se entrega n+4 (n+3 con `tx_adelanto_4 = false`). Un hueco en las muestras no cambia la cuenta de subtramas: se sigue desde la marca nueva.

## Qué cambia para quien lo usa

- `lte-softmodem` solo admite `-O ARCHIVO`, `--external-clock`, `-S` (sin efecto) y `-h`. Las demás opciones de OAI ya no existen.
- `ul_msg3_1807 = false` se rechaza: era la demodulación de LTE de OAI. `true` se sigue aceptando.
- La sonda de energía por subtrama del registro (`NPUSCH-P`) ya no está. En su lugar hay una línea al empezar cada escucha y otra con el resultado y la SNR.
- Desaparecen la ventana gráfica y su biblioteca (libforms).

## Qué queda de OAI en la capa física

- El receptor NPUSCH heredado, hasta la prueba de campo.
- El controlador del USRP ([radio](radio.md)).

## Información de sistema y transformada (25-12-2026)

Eran las dos últimas piezas de OAI en el camino de la bajada, aparte del controlador. **No mejoran** velocidad ni conexión: emiten lo mismo.

| | Antes | Ahora |
|---|---|---|
| MIB, SIB1 y SIB2/3 | `asn1_msg_NB_IoT.c`, con una copia intermedia de la configuración en estructuras de OAI | `enb/openair2/RRC/NB/codec_si_nb.c`, directo desde la configuración. `si_nb.c` guarda lo que se emite y vuelve a codificar el MIB cada 640 ms y el SIB1 cada 41 s |
| Memoria | El hilo de radio reservaba memoria en cada SIB1 y no la soltaba | No reserva |
| Transformada | `lte_dfts.c`, 15 577 líneas y sus tablas para todos los tamaños de LTE | `idft.hpp`, 150 líneas |
| Los 14 símbolos de una subtrama, en este PC | 11,2 µs (512 puntos), 1,9 µs (128) | 7,5 µs y 1,3 µs |
| CPU media por subtrama en reposo, a 25 PRB (seis pares de pasadas) | 64 µs | 59 µs |

**Comprobado.** El codificador, contra el de OAI con 100 000 configuraciones al azar: los tres mensajes iguales byte a byte. La transformada, contra la de OAI con dos millones de símbolos, también a fondo de escala: iguales bit a bit. Las dos comparaciones se hicieron antes de borrar lo viejo. En el repositorio quedan los bytes de la configuración de campo y las huellas de la transformada, que se comprueban en cada construcción.

El MAC toma ahora de `codec_si_nb.h` dónde anuncian el MIB y el SIB1 los demás mensajes. Antes esos números estaban repetidos en dos archivos.

## Cómo se prueba

- `nb/pruebas/radio.cpp`: transformada, modulador, campos de la DCI, huecos en las muestras, fallos del equipo, vuelta de la hipertrama y trato con el receptor heredado, con un equipo simulado.
- `enb/tests/narrowcast/planificador.py`: las órdenes, en 1152 celdas, contra las huellas grabadas con OAI.
- `enb/tests/narrowcast/exactitud.py`: el detector de preámbulos contra la versión de campo.
- `enb/tests/narrowcast/sib1.c`: el MIB, el SIB1 y el SIB2/3 de 20 000 configuraciones, descodificados y comparados campo a campo.
- `tools/candidata.sh` y `tools/ue-bateria.sh`: el eNB entero.
