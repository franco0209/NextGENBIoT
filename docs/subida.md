# Receptor de subida nuevo (NPUSCH)

El receptor heredado perdía la mayoría de los bloques en campo: 385 fallidos y 84 correctos en la sesión 121242. El nuevo (`nb/phy/ul`, C++20, escrito desde TS 36.211 y 36.212) necesita **entre 4 y 12 dB menos de señal**. Es el que usa el eNB por defecto.

**Todo lo que sigue está medido con un módem simulado. Falta validarlo en campo.**

## Resultados [Medido]

SNR por tono de 15 kHz a la que se pierde el 10 % de los bloques (menos es mejor):

| Caso | Heredado | Nuevo | Mejora |
|---|---:|---:|---:|
| Msg3, canal ideal | 7,9 dB | 3,6 dB | 4,3 dB |
| Msg3, 200 Hz de desfase | 9,6 dB | 3,6 dB | 6,0 dB |
| Msg3, canal que varía (2 Hz) | 16,5 dB | 12,3 dB | 4,2 dB |
| **Msg3, señal floja en el convertidor** | **no decodifica** | 3,6 dB | — |
| Msg3 en BPSK (MCS 0) | no decodifica | −3,5 dB | — |
| Datos de 328 bits, un envío | 7,8 dB | 1,1 dB | 6,7 dB |
| **Los mismos, hasta 4 envíos** | 7,6 dB | −4,2 dB | **11,8 dB** |
| Los mismos, canal que varía (5 Hz) | 18,2 dB | 10,2 dB | 8,0 dB |
| Datos de 1384 bits | 10,0 dB | 4,8 dB | 5,2 dB |
| ACK/NACK | 6,3 dB | −1,7 dB | 8,0 dB |

- **Falsas alarmas con solo ruido:** 7 de 8000 en ACK/NACK y ninguna en 2000 Msg3. El heredado siempre contesta algo, también sin señal.
- **Tiempo de la subtrama que decodifica**, peor caso: 0,2 ms en el Msg3, 0,6 ms con 328 bits y 1,1 ms con 1384 bits cuando falla. En las demás subtramas, unos 6 µs.

## Por qué el heredado perdía tanto

1. **Se quedaba sin números.** Trabaja con enteros de 16 bits y descarta 15 bits tras cada producto. Con una señal floja, el canal estimado por el símbolo se redondea a cero y no queda nada que decodificar, por buena que sea la relación señal/ruido. Es una explicación probable de los fallos de campo [Inferencia]: no se sabe a qué nivel llegaba la señal.
2. **No combinaba las retransmisiones.** Cada envío borraba lo recibido antes (`round` siempre valía 0), así que repetir no ayudaba.
3. **Canal pobre.** Promediaba los dos pilotos de cada subtrama, sin corregir el desfase de frecuencia.
4. **ACK por mayoría.** Contaba 16 decisiones duras y exigía 12, sin usar la fuerza de cada una.

## Cómo funciona el nuevo

Demodula el tono de cada UE en coma flotante → estima el desfase de frecuencia con todos los pilotos (±600 Hz) → sigue el canal con una ventana que se adapta a lo rápido que cambia → mide el ruido y calcula las LLR → las suma a las de envíos anteriores del mismo bloque → turbo. Si falla, usa los datos casi decididos como pilotos y repite. Si la información recibida no alcanza para el bloque, no lo intenta. Un envío sin señal (el UE no oyó la concesión) no cuenta.

Solo trata un tono a 15 kHz, que es lo que programa el MAC. Para lo demás, el eNB usa el heredado.

## El módem simulado y el banco

- `nb/sim/ue_npusch.hpp`: transmisor NPUSCH desde la especificación, formatos 1 y 2. `nb/sim/canal.hpp`: ruido, desfase de frecuencia, retardo, desvanecimiento y cuantización.
- **Por qué se puede confiar en él:** el receptor heredado, que el 16-12 descifró a un SIM7000G real, decodifica el 100 % de su señal limpia en Msg3, datos y ACK. Esto vale para la celda 0; otras celdas solo se han probado con el receptor nuevo.
- El banco corre dentro del eNB, con el receptor heredado real y su inicialización real:
  ```
  tools/banco-subida.sh escenarios.txt salida      # formato en nb/sim/banco_subida.cpp
  python3 tools/banco_subida.py salida
  ```
- `nb/pruebas/subida.cpp` es una prueba de 2 segundos que se ejecuta en cada construcción.

## Qué hacer en campo

1. Primera sesión con `ul_receptor = "ambos"`: se entrega el bloque que consiga cualquiera de los dos y el registro compara (`[NPUSCH] comparacion: ...`).
2. Cada recepción deja una línea con SNR, desfase de frecuencia y número de envíos: `[NPUSCH] formato 1 recibido: SNR 9.3 dB, CFO -42 Hz, ...`. Es la primera medida real de cómo llega el módem.

## Qué no demuestra

Un módem simulado no reproduce el oscilador, el arranque del transmisor ni las interferencias de uno real. Tampoco se ha probado con desfases que cambien durante el bloque, ni con retardos mayores que el prefijo cíclico (4,7 µs, unos 700 m).
