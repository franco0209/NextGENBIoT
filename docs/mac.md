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

La prueba son dos cambios en una copia del código, sin incorporar. Pasó 8 casos de la batería, no los 34, y solo sin ruido.

## Qué limita hoy

1. **La subida usa solo los tonos 0 a 2, los del NPRACH** (12 subportadoras de 3,75 kHz). Un bloque de 80 ms casi siempre choca con él y se retrasa 64 ms. Los tonos 3 a 11 no se usan.
2. **La capa física no escucha el NPUSCH durante 12 subtramas en cada NPRACH**, sea cual sea el tono (`rx_ulsch_Gen_NB_IoT`). Sin quitar esto, cambiar de tono no sirve: se pierde un bloque de cada cinco.
3. **RAR → Msg4, 256 ms:** es el periodo del espacio de búsqueda común (Rmax 16 × G 16). Sale del `.conf`, no del MAC. Al bajarlo se acortan también la ventana del RAR y el temporizador de contención.
4. **RNTI fijo `0x0101`** y estado en variables globales: un solo módem.
5. **Bajada con 4 repeticiones y MCS 4 fijos:** 54 ms por cada 680 bits. No se toca sin datos de campo.

## Lo que falta saber

- Si el SIM7000G transmite por un tono distinto de 0 a 2 mientras pasa el NPRACH. TS 36.211 10.1.3.6 aplaza la subida cuando coinciden elementos de recurso, o sea también en frecuencia; se ha contrastado con textos que reproducen la norma, no con el original. Tiene que poder desactivarse en el `.conf`.
- Si el NPRACH de otro módem se detecta igual con una subida fuerte en un tono vecino.

## Orden

1. Núcleo `nb/mac` en C++20, sin globales: estado por módem, calendario de bajada y rejilla de subida por tono y subtrama. Incluye lo que hoy está en `IF_Module_L2_primitives_NB_IoT.c` (turnos, reenvíos, liberación).
2. Sustituir el de OAI **con las mismas decisiones**, para que la bajada idéntica bit a bit siga sirviendo de comprobación. Borrar el viejo.
3. Una mejora por commit, con su antes y después: tonos 3 a 11, periodo del espacio común, repeticiones y MCS configurables.
4. Varios módems: RNTI propio, inactividad que libere la conexión (hoy un módem que desaparece dejaría su sitio ocupado en el RRC), RLC por RNTI y dos módems en el UE simulado. El receptor de subida es único: al principio, una subida a la vez.
