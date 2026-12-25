# RLC propio

**El RLC, el PDCP, el GTP-U y el UDP de OAI ya no están** (25-12-2026). Los sustituye `nb/rlc/rlc.hpp`, un archivo en C++20 sin nada de OAI. Con los datos por NAS (CP-CIoT) solo hay un canal por módem, SRB1bis, que no lleva PDCP; y por el GTP-U del eNB no pasaba nada.

| Archivo | Qué hace |
|---|---|
| `nb/rlc/rlc.hpp` | RLC con confirmación (AM, TS 36.322): trocear, numerar, pedir lo que falta, repetir y volver a montar |
| `nb/mac/mac.hpp` | Lleva un RLC dentro de cada módem |
| `nb/mac/cola.hpp` | La cola por la que el RRC entrega mensajes al MAC, sin cerrojos |
| `nb/pruebas/rlc.cpp` | Sus pruebas; `./rlc velocidad` mide lo que tarda |

## Qué cambia

- **El RLC nace con la conexión.** Antes lo preparaba el hilo del RRC después de mandar el Msg4; si se retrasaba, el primer mensaje del módem se perdía sin que nadie se enterara. Ya no puede pasar ([O47](correcciones.md)).
- **Nada pasa de una conexión a la siguiente.** Cada una lleva un número, y lo que el RRC mande para una que ya terminó se descarta.
- **Un salto en la numeración se pide al momento.** En NB-IoT los bloques llegan en orden, así que un hueco es una pérdida: no hay que esperar `t-Reordering`.
- **A un módem que no oye no se le insiste.** Si pierde un bloque en sus siete envíos, se le da turno y se espera a que hable. Un corte de señal no gasta las repeticiones del RLC; a los 30 s sin oírlo se da por perdido, como antes.
- **Al que oye y no confirma** se le repite hasta `max_retx_threshold` y se pide al MME que lo libere, una sola vez.
- **Ya no hay puertos abiertos hacia el SGW** ([O51](correcciones.md)). El eNB le da al MME una dirección y un identificador de túnel porque S1AP obliga, pero ahí no escucha nadie.

## Qué se nota y qué no

Medido el 25-12-2026 sin radio, con la versión anterior y la nueva a la vez.

| | Antes | Ahora |
|---|---|---|
| Memoria del eNB en marcha | 113 MB | **76 MB** |
| Imagen que se lleva al campo | 55 MB | **37 MB** |
| Código | | **unas 60 000 líneas menos** |
| Conexiones que se quedan colgadas si el equipo va ahogado ([O47](correcciones.md)) | 70 de 1344 en la peor tanda | no puede pasar |
| Un mensaje GTP-U desconocido ([O51](correcciones.md)) | para el eNB | no hay puerto |
| El eNB se cae al arrancar si el RRC se retrasa ([O52](correcciones.md)) | siempre | nunca |
| CPU del hilo de radio, por subtrama | unos 62 µs | igual |
| Accesos que conectan a −3 dB (`msg3_mcs = 0`, `turno_sin_ack`) | 94 % | 95 % |
| Lo mismo con cuatro módems y desvanecimiento, a 4 dB | 100 % | 100 % |
| Ping a un módem dormido, desde que oye el aviso (12 a la vez, Open5GS) | 2970 ± 109 ms | 2908 ± 108 ms |
| Segundo ping, 4 s después | 5268 ± 88 ms | 5143 ± 66 ms |
| Descargas de 1400 bytes que acaban pese a un corte de 1, 3, 6 o 12 s | 96 de 96 | 96 de 96 |

**No hace el eNB más rápido ni le da más alcance.** Eso depende de la radio y del planificador, y no han cambiado. Lo que da es menos memoria, menos código y tres fallos menos.

## Cómo funciona

Los mensajes por enviar son un flujo de bytes en un anillo de 32 KiB. Una PDU es un tramo de ese flujo, y un reenvío, un trozo del tramo: las cabeceras se escriben al salir, así que repetir en trozos más pequeños no copia ni guarda nada. No usa memoria dinámica: son 65 KB por conexión y las 64 se reservan al arrancar. Pedirlos cuando llega el módem costaba a veces medio milisegundo en el hilo de radio.

- El plazo para repetir (`t-PollRetransmit`) es de 500 ms y empieza cuando el módem confirma que tiene el bloque, no al mandarlo ([O26](correcciones.md)).
- De subida guarda hasta 32 PDU a la espera de una anterior. Las demás se vuelven a pedir.
- Lo que manda el módem se comprueba entero antes de hacerle caso; lo que no encaja se descarta con `PDU RLC descartada` y no mueve nada.
- Mensajes de hasta 1600 bytes hacia el módem, el límite de NB-IoT (TS 36.323 4.3.1), y de hasta 4000 desde el módem.

En el `.conf` valen `poll_pdu`, `poll_byte` y `max_retx_threshold`. Los tres plazos de `srb1_parameters` y el puerto de S1U se aceptan y no hacen nada.

## Cómo se comprobó

Todo en simulación; falta el campo.

- **Desde cero, la bajada es idéntica bit a bit** a la de antes en reposo, con accesos, con el X300 simulado y con dos RX OVERFLOW a ritmo real.
- **A ritmo real** salen a veces envíos tardíos, como otros días en este PC: 43 en doce pasadas con la versión nueva y 44 con la anterior, alternadas o a la vez. Cuando llegan en ráfaga les pasa a las dos (22 y 25 en la misma pasada). Por eso `tools/candidata.sh` puede acabar en error. El tiempo real se valida en el laboratorio.
- **El RLC solo** (`nb/pruebas/rlc.cpp`, en cada construcción): 480 000 PDU al azar y dos extremos hablando con pérdidas, con AddressSanitizer.
- **La batería del módem simulado:** 108 de 108 (25 y 6 PRB), y los 54 casos de 6 PRB con el eNB bajo AddressSanitizer.
- **Contra Open5GS:** 1416 llamadas a módems dormidos, repartidas entre las dos versiones. Con buena señal vuelven todos los pings; a −2 dB, los 36 con la nueva y 35 de 36 con la anterior.
- **Mensajes RRC y S1AP al azar:** ocho millones, sin fallos.
