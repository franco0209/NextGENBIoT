# MAC propio

**El planificador de OAI ya no está** (22-12-2026). Lo sustituye `nb/mac`, en C++20 y sin cabeceras de OAI, unido al eNB por `enb/openair2/MAC_NB`. Cada módem lleva dentro su [RLC](rlc.md).

| Archivo | Qué hace |
|---|---|
| `nb/mac/mac.hpp` | Accesos, módems, RAR, Msg4, datos, reenvíos, concesiones y liberación |
| `nb/mac/recursos.hpp` | Qué subtramas de bajada y qué tonos de subida quedan libres |
| `nb/mac/cabecera.hpp` | Lee las cabeceras MAC de subida; todo límite se comprueba aquí |
| `nb/mac/subida.hpp` | Duración de cada concesión según la señal |
| `nb/mac/cola.hpp` | Lo que el RRC manda al MAC, de un hilo a otro |
| `enb/openair2/MAC_NB/mac_nb.c` | Lo une a la capa de radio y al RRC |
| `enb/openair2/MAC_NB/config_nb.c` | Lo que el SIB2 anuncia, para la capa física y el planificador |

**Con un módem toma las mismas decisiones que el de OAI, así que por sí solo no cambia ningún tiempo ni ningún kbit/s.** Lo que gana es atender a [varios a la vez](#varios-módems-a-la-vez), que el otro no podía. Las mejoras de abajo se hicieron sobre el viejo y siguen igual en el nuevo.

## Cómo se comprobó

- **En la sombra:** los dos MAC dentro del mismo eNB, con las mismas entradas, comparando en cada subtrama todos los campos y bytes de lo que ordenan. **0 diferencias en 144 pasadas** del UE simulado (36 casos, 25 y 6 PRB, mejoras apagadas y encendidas). Detectó un periodo de NPRACH mal puesto, así que la comparación sabe fallar.
- **Con el nuevo al mando y el viejo borrado:** construcción desde cero con todas las pruebas; bajada idéntica bit a bit en reposo, con accesos, con el X300 simulado y con dos RX OVERFLOW; lo mismo antes y después de la vuelta de la hipertrama; y 144 de 144 pasadas del UE simulado, con los mismos mensajes RRC y NAS y los mismos tiempos.
- **`nb/pruebas/mac.cpp`**, en cada construcción: 300 000 subtramas con sucesos al azar, revisadas por un juez aparte (nada se solapa, cada DCI cae en su espacio de búsqueda, cada espera se respeta), y 300 000 cabeceras MAC al azar. Sin errores de AddressSanitizer ni UBSan.

**Sin probar al aire.** Cambios a propósito respecto al de OAI: los resultados de subida que llegan juntos se atienden en orden (antes podía perderse uno) y el tiempo no se reajusta en cada vuelta de la hipertrama.

## Fallos heredados, corregidos

Se copiaron primero para que la comparación fuera exacta, y se quitaron después (22-12-2026).

| Banco del planificador, configuración de campo | Como OAI | Ahora |
|---|---|---|
| Conectar detrás de 5 preámbulos ajenos que llegan a la vez | 2,2 s | 1,0 s |
| Lo mismo con 10 | 4,0 s | 1,0 s |
| Lo mismo con 20 | 7,6 s | 1,0 s |
| Órdenes de radio a un módem que ya no está | 376 por minuto, sin fin | 0, tras 13 turnos sin respuesta |

- **Se contestaban preámbulos caducados.** El módem solo espera el RAR 512 ms con la configuración de campo, y el eNB seguía respondiendo a los viejos por orden. Ahora cada acceso caduca cuando el módem deja de esperar, y el Msg4 va antes que los RAR.
- **Un módem que desaparecía seguía recibiendo concesiones.** Si vuelve, lo hace con un acceso.
- De paso: los datos del RACH que el SIB2 guarda por puntero apuntaban a una variable local de una función ya terminada. No afectaba a lo emitido.

El UE simulado da lo mismo que antes: 144 de 144 casos, con los mismos mensajes.

## Varios módems a la vez

Hecho el 22-12-2026. **Con dos módems, el MAC de OAI completa el intercambio de uno solo; ahora lo completan todos**, probado hasta 8 en el UE simulado y hasta 20 en el banco del planificador.

| Banco del planificador: todos aparecen a la vez | Configuración de campo | Con las mejoras |
|---|---|---|
| 2 módems conectados en | 0,5 s | 0,2 s |
| 8 | 1,6 s | 0,6 s |
| 20, hasta 4 por NPRACH | 3,6 s | 1,7 s |

La celda no da más kbit/s por tener más módems: el receptor atiende una subida cada vez y se reparten la misma capacidad por turnos.

- **Cada módem con su RNTI**, desde `0x0101`: hasta 64 en el MAC y 32 conexiones en el RRC.
- **La capa física avisa de todos los preámbulos de la ocasión**, no solo del más fuerte, hasta 4. En la prueba, 1800 de 1800 detectados y ninguno inventado, con hasta 3 dB entre ellos. Uno más de 6 dB por debajo de otro se descarta, igual que antes: vuelve a intentarlo.
- **Un solo RAR para los de la misma ocasión.** Comparten RA-RNTI, y el módem que recibe una orden deja de mirar las siguientes. Detrás de un RAR caben 3 Msg3; un cuarto espera al siguiente espacio común y, con la configuración de campo, puede tener que repetir el preámbulo.
- **El que está entrando tiene prioridad** sobre los datos de los ya conectados: su plazo es corto. Sin esto, 20 módems tardaban 23 s en entrar en vez de 6 (con un preámbulo por NPRACH).
- **El módem que desaparece deja libre su sitio.** Tras 12 turnos perdidos se le pregunta cada 5 s; a los 30 s sin oírlo se pide al MME que lo libere (`radio-connection-with-ue-lost`). Un corte de señal más corto no tira la conexión.
- **El que está callado pero sigue ahí no se libera,** salvo que se encienda `inactividad`: pasados los primeros 200 turnos se le pregunta una vez por minuto. A un módem dormido solo se le puede mandar algo si además se enciende `paging` ([avisos](paging.md)). Los dos vienen apagados.

Comprobado: 160 de 160 pasadas del UE simulado (40 casos, 25 y 6 PRB, mejoras apagadas y encendidas); construcción desde cero con todas las pruebas; bajada idéntica bit a bit en reposo, y con accesos salvo los turnos que ya no se dan a un módem ausente; vuelta de la hipertrama. Con un solo módem los mensajes hacia el MME son los de antes, menos en un caso: si el módem se reinicia, ahora se pide liberar su conexión vieja.

Fallos que aparecieron por el camino:

- **El retardo de la bajada se contaba mal** cuando había que esperar: en subtramas seguidas, no en subtramas NB-IoT (TS 36.213 16.4.1). Con un módem casi siempre era cero. Tampoco se manda ya nada con un SIB2 entre la orden y los datos, porque no está claro si el módem lo cuenta. Coste: algún reenvío del Msg4 sale 256 ms después.
- **Con el RLC rendido, el MAC se atascaba** pidiéndole unos datos que ya no daba, y no volvía a preguntar al módem.

# Punto de partida

Medido el 22-12-2026 con el UE simulado a 25 PRB, sin ruido y con la configuración de campo (imagen con el RRC propio, `5341af6`). Los tiempos son de radio, no de CPU.

## Por qué se reescribió

No es por CPU: el ejecutable entero (MAC, capa física y receptor) gasta alrededor de un tercio de unos 100 µs por subtrama de 1000. Lo que limita es cómo reparte el tiempo de radio y que solo sabe llevar un módem.

| | MAC de OAI | Prueba desechable |
|---|---|---|
| Preámbulo → Msg4 | 320 ms | 320 ms |
| Preámbulo → respuesta NAS confirmada | 788 ms | 691 ms (-12 %) |
| Subida de 3000 bytes, hasta el final | 4691 ms | 3891 ms (-17 %) |
| Subida sostenida | 5,5 kbit/s | 6,8 kbit/s (+24 %) |
| NAS de bajada de 1400 bytes, hasta el final | 2834 ms | 2834 ms |
| Módems a la vez | 1 | 1 |

La prueba son dos cambios en una copia del código, sin incorporar. Pasó 8 casos de la batería, no los 34, y solo sin ruido. Ya está incorporada: [subida durante el NPRACH](#subida-durante-el-nprach).

## Qué limitaba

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

`ul_adaptativa` en el `.conf`, **apagado por defecto**. Es la primera pieza de `nb/mac` (`subida.hpp`, sin nada de OAI). Antes, casi toda concesión duraba 80 ms, aunque el módem mandara 13 bytes: se elegía siempre el MCS más bajo.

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

## Turno cuando no se oye el ACK del Msg4

`turno_sin_ack` en el `.conf`, **apagado por defecto** (24-12-2026). Si el ACK del Msg4 no llega, el módem puede estar ya conectado: además de repetir el Msg4, se le da turno en su espacio de búsqueda y se le guarda el RNTI. Con `msg3_mcs = 0` y −3 dB conecta el 94 % de los accesos en vez del 66 ([qué pasaba y qué se hizo](correcciones.md), O46; [medidas](ue-simulado.md#el-turno-sin-ack-24-12-2026)).

## Del preámbulo al primer dato

Medido el 25-12-2026 con el módem simulado, a 25 PRB, tiempo real y buena señal. Medias, en ms desde el preámbulo: ocho accesos hasta el Msg5 y cuatro registros contra Open5GS, repartidos por todo el ciclo de radio. La espera al siguiente NPRACH (de 0 a 320 ms) va aparte.

| Etapa | Valores de campo | Modo rápido |
|---|---|---|
| Msg2 (RAR) recibido | 223 | 64 |
| Msg3 enviado | 244 | 85 |
| Msg4 recibido | 544 | 160 |
| Msg5 enviado | 700 | 254 |
| Llega la autenticación | 776 | 330 |
| Llega la orden de seguridad | 1052 | 515 |
| Llega el Attach Accept | 1423 | 767 |
| Attach complete en el eNB | 1636 | 837 |

- **El modo rápido son las tres mejoras de arriba:** `ul_en_nprach`, `ul_adaptativa` y espacio común cada 64 ms. En el laboratorio, el perfil `7`. No está probado con el SIM7000G.
- **Con los valores de campo no ha cambiado nada:** la versión del 22-12, que aún llevaba el MAC, el RRC, el RLC y el receptor de OAI, da los mismos tiempos.
- **Cada Msg3 perdido cuesta unos 900 ms.** Con 2 dB en la subida se pierden dos de cada tres y la primera respuesta NAS tarda 2,7 s; con `msg3_mcs = 0`, ninguno de 24 y 1,1 s.
- **De campo no hay tiempos por mensaje.** El 16-12 solo consta que el módem se dio por registrado entre 44 y 107 s después de encender su radio.

## Cuánto espera un módem para pedir turno

Un módem conectado que tiene algo que mandar y no recibe turno espera a que venza `logicalChannelSR-ProhibitTimer` y pide uno con un preámbulo. El Msg4 le anuncia 128 periodos de su espacio de búsqueda, 4,1 s. El comentario heredado de OAI decía 8 periodos (0,26 s), pero acortarlo es peor. Pings que se contestan cuando llega uno a la vez a N módems dormidos (`./mac avalancha 40`, valores de campo):

| Módems | 4,1 s | 1 s | 0,26 s |
|---|---|---|---|
| 4 | 100 % | 100 % | 95 % |
| 8 | 100 % | 100 % | 79 % |
| 12 | 100 % | 86 % | 45 % |
| 20 | 99,9 % | 32 % | 19 % |

Con poca espera, los que aguardan su turno vuelven a entrar todos y llenan la celda ([O50](correcciones.md)). Los 4,1 s se notan poco: el eNB da turno sin que se lo pidan durante el primer medio minuto de silencio, así que solo espera un módem que siga conectado y lleve más tiempo callado. Con `inactividad` puesta, para entonces ya está dormido, y al despertar no espera.

## Lo que falta saber

- Qué SNR llega del SIM7000G en la instalación real: de eso depende cuánto se gana con `ul_adaptativa`. En simulación no hay ruido (72 dB).
- Si el SIM7000G transmite por un tono distinto de 0 a 2 mientras pasa el NPRACH. TS 36.211 10.1.3.6 aplaza la subida cuando coinciden elementos de recurso, o sea también en frecuencia; se ha contrastado con textos que reproducen la norma, no con el original. Si no lo hace, con `ul_en_nprach` se perderían bloques; por eso viene apagado.

## Orden

1. ~~Núcleo propio y sustitución con las mismas decisiones.~~ Hecho.
2. ~~Corregir los dos [fallos heredados](#fallos-heredados-corregidos).~~ Hecho.
3. Una mejora por commit, con su antes y después: repeticiones de bajada configurables.
4. ~~Varios módems.~~ Hecho, con una subida a la vez. Para sumar kbit/s haría falta que el receptor atendiera varios tonos a la vez.
