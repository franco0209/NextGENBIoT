# MAC propio: punto de partida y objetivos

Medido el 22-12-2026 con el UE simulado a 25 PRB, sin ruido y con la configuración de campo (imagen con el RRC propio, `5341af6`). Los tiempos son de radio, no de CPU.

## Por qué se reescribe

No es por CPU: el ejecutable entero (MAC, capa física y receptor) gasta alrededor de un tercio de unos 100 µs por subtrama de 1000. Lo que limita es cómo reparte el tiempo de radio y que solo sabe llevar un módem.

| | MAC actual | Prueba desechable |
|---|---|---|
| Preámbulo → Msg4 | 320 ms | 320 ms |
| Preámbulo → respuesta NAS confirmada | 788 ms | 691 ms (-12 %) |
| Subida de 3000 bytes, hasta el final | 4691 ms | 3891 ms (-17 %) |
| Subida sostenida | 5,5 kbit/s | 6,8 kbit/s (+24 %) |
| NAS de bajada de 1400 bytes, hasta el final | 2834 ms | 2834 ms |
| Módems a la vez | 1 | 1 |

La prueba son dos cambios en una copia del código, sin incorporar. Pasó 8 casos de la batería, no los 34, y solo sin ruido. Ya está incorporada: [subida durante el NPRACH](#subida-durante-el-nprach).

## Qué limita hoy

1. **La subida usa solo los tonos 0 a 2, los del NPRACH** (12 subportadoras de 3,75 kHz). Un bloque de 80 ms casi siempre choca con él y se retrasa 64 ms. Los tonos 3 a 11 no se usan.
2. **La capa física no escucha el NPUSCH durante 12 subtramas en cada NPRACH**, sea cual sea el tono (`rx_ulsch_Gen_NB_IoT`). Sin quitar esto, cambiar de tono no sirve: se pierde un bloque de cada cinco.
3. **RAR → Msg4, 256 ms:** es el periodo del espacio de búsqueda común (Rmax 16 × G 16). Sale del `.conf`, no del MAC. Al bajarlo se acortan también la ventana del RAR y el temporizador de contención.
4. **RNTI fijo `0x0101`** y estado en variables globales: un solo módem.
5. **Bajada con 4 repeticiones y MCS 4 fijos:** 54 ms por cada 680 bits. No se toca sin datos de campo.

## Subida durante el NPRACH

Hecho el 22-12-2026 sobre el MAC heredado: `ul_en_nprach` en el `.conf`, **apagado por defecto** hasta probarlo con el SIM7000G. La escucha en la capa física, la clave y la regla del UE simulado seguirán con el MAC nuevo.

| 25 y 6 PRB, sin ruido | Apagado | Encendido |
|---|---|---|
| Preámbulo → respuesta NAS confirmada | 788 ms | 691 ms (-12 %) |
| Subida de 1000 bytes, hasta el final (25 PRB) | 2068 ms | 1718 ms (-17 %) |
| Subida de 3000 bytes, hasta el final | 4691 ms | 3891 ms (-17 %) |
| Subida sostenida | 5,5 kbit/s | 6,8 kbit/s (+24 %) |
| Bajada | igual | igual |
| Batería del UE simulado | 34 de 34 | 34 de 34 |

- Los datos van por el tono libre más alejado del NPRACH (el 11 con la configuración de campo). Los ACK y el Msg3 siguen en los tonos 0 a 2, fuera del NPRACH.
- El receptor atiende una transmisión a la vez: se anota cada subida concedida y ninguna otra puede coincidir en el tiempo ni ir pegada.
- **Preámbulo de otro módem con una subida al lado** (`enb/tests/narrowcast/nprach_vecino.py`, sin desvanecimiento, 150 pruebas por caso): por el tono 11 no se pierde ninguno con datos hasta 25 dB más fuertes; a 30 dB, entre 0 y 8 %; a 40 dB, todos. Por el tono 4, junto al NPRACH, ya se pierden entre 6 y 17 % a 25 dB. Los datos por el tono 11 nunca parecieron un preámbulo.

## Espacio común cada 64 ms

Medido el 22-12-2026. No cambia código, solo el `.conf`; los temporizadores del módem se cuentan en periodos y se multiplican por cuatro para que duren lo mismo:

```
npdcch_StartSF_CSS_RA                = 4;    # antes 16: periodo Rmax x G = 64 en vez de 256
rach_raResponseWindowSize_NB         = 8;    # antes 2
rach_macContentionResolutionTimer_NB = 16;   # antes 4
```

| UE simulado, 38 accesos | Campo (256 ms) | 64 ms y `ul_en_nprach` |
|---|---|---|
| Preámbulo → Msg4, media | 367 ms | 140 ms (-62 %) |
| Preámbulo → Msg4, peor | 705 ms | 191 ms |
| Preámbulo → respuesta NAS confirmada, media (23 accesos) | 1036 ms | 773 ms (-25 %) |
| Batería a 25 y 6 PRB | 34 de 34 | 34 de 34 |

La mejora hasta el Msg4 sale solo del periodo. Con el NAS largo casi no se nota: 3000 bytes de subida tardan 3860 ms, frente a 3891 con solo `ul_en_nprach`.

El módem lee estos valores en el SIB2, así que no hay nada propio que tenga que aceptar, pero **no se ha probado con el SIM7000G**. La plantilla sigue con los valores de campo. Menos de 64 no sirve: el Msg3 acaba unas 28 subtramas después del RAR y el Msg4 cae en el mismo sitio. En el simulador, `G_CSS=4 tools/ue-simulado.sh ...`.

## Concesiones según la señal

`ul_adaptativa` en el `.conf`, **apagado por defecto**. Es la primera pieza de `nb/mac` (`subida.hpp`, sin nada de OAI) y pasará tal cual al MAC nuevo. Antes, casi toda concesión duraba 80 ms, aunque el módem mandara 13 bytes: se elegía siempre el MCS más bajo.

Ahora se usa la SNR que mide el receptor en cada bloque, con 8 dB de margen, y se concede lo más corto que esa señal aguanta. Nunca dura más que antes. Un bloque perdido resta 6 dB a la medida, y se repite con el mismo tamaño.

| Duración en ms según la SNR | 9 dB o menos, o sin medida | 12 dB | 15 dB | 18 dB o más |
|---|---|---|---|---|
| 13 bytes | 16 | 16 | 8 | 8 |
| 25 bytes | 32 | 24 | 16 | 16 |
| 60 bytes (el turno por si acaso) | 80 | 48 | 32 | 24 |
| 125 bytes (el máximo) | 80 | 80 | 64 | 48 |

`nb/pruebas/concesion.cpp` pasa los 56 tamaños por el receptor de verdad a la SNR que se les supone, sin el margen y en canal fijo: el peor pierde 2 bloques de 60.

Las tres mejoras juntas (`ul_en_nprach`, `ul_adaptativa` y espacio común cada 64 ms), UE simulado sin ruido, 25 PRB:

| | Configuración de campo | Con las tres |
|---|---|---|
| Preámbulo → Msg4, media de 41 accesos | 373 ms | 132 ms (-65 %) |
| Preámbulo → respuesta NAS confirmada, intercambio corto | 788 ms | 438 ms (-44 %) |
| Subida de 3000 bytes, hasta el final | 4691 ms | 3123 ms (-33 %) |
| La misma, perdiendo una subida de cada tres | 6838 ms | 4403 ms (-36 %) |
| Subida sostenida | 5,5 kbit/s | 8,0 kbit/s (+45 %) |
| NAS de bajada de 1400 bytes, hasta el final | 2834 ms | 2708 ms (-4 %) |
| Batería a 25 y 6 PRB | 36 de 36 | 36 de 36 |

Es el mejor caso: en campo, lo que aporte `ul_adaptativa` depende de la señal.

## Lo que falta saber

- Qué SNR llega del SIM7000G en la instalación real: de eso depende cuánto se gana con `ul_adaptativa`. En simulación no hay ruido (72 dB).
- Si el SIM7000G transmite por un tono distinto de 0 a 2 mientras pasa el NPRACH. TS 36.211 10.1.3.6 aplaza la subida cuando coinciden elementos de recurso, o sea también en frecuencia; se ha contrastado con textos que reproducen la norma, no con el original. Si no lo hace, con `ul_en_nprach` se perderían bloques; por eso viene apagado.

## Orden

1. Núcleo `nb/mac` en C++20, sin globales: estado por módem, calendario de bajada y rejilla de subida por tono y subtrama. Incluye lo que hoy está en `IF_Module_L2_primitives_NB_IoT.c` (turnos, reenvíos, liberación).
2. Sustituir el de OAI **con las mismas decisiones**, para que la bajada idéntica bit a bit siga sirviendo de comprobación. Antes de borrar el viejo, grabar por subtrama lo que recibe y lo que ordena, y reproducirlo contra el nuevo: las capturas de bajada no cubren los datos, las concesiones ni los reenvíos. El reenvío del Msg3 no se porta: es código muerto.
3. Una mejora por commit, con su antes y después: repeticiones de bajada configurables.
4. Varios módems: RNTI propio, inactividad que libere la conexión (hoy un módem que desaparece dejaría su sitio ocupado en el RRC), RLC por RNTI y dos módems en el UE simulado. El receptor de subida es único: al principio, una subida a la vez.
