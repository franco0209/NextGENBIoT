# RRC de NB-IoT propio

Sustituye entero al RRC de OAI (22-12-2026). Solo hace lo que usa un eNB NB-IoT con el plano de control de CIoT (CP-CIoT): acceso, NAS en los dos sentidos, Initial Context Setup y liberación. Los datos del módem van en mensajes NAS por SRB1bis.

| Pieza | Qué hace |
|---|---|
| `nb/rrc/` | Núcleo en C++20: la tabla de conexiones y qué se hace con cada evento. Sin memoria dinámica, colas, ASN.1 ni cabeceras de OAI |
| `enb/openair2/RRC/NB/codec_nb.c` | Entre los mensajes ASN.1 (asn1c) y las estructuras del núcleo. Lo que viene del módem se comprueba aquí |
| `nb/control/` | El hilo que le da los mensajes de la radio y del MME, y hace lo que pide ([control](control.md)) |
| `enb/openair2/RRC/NB/codec_si_nb.c`, `si_nb.c` | MIB, SIB1 y SIB2/3: cómo se codifican desde la configuración, y cuáles toca emitir. Hasta el 25-12-2026 los codificaba el código del fork |
| `nb/pruebas/rrc.cpp` | Pruebas del núcleo, con un caso por cada error del RRC heredado (O28, O30, O37, O39, O40, O42 y O43) |

## Cómo funciona

```
Libre --Msg3--> EsperaMsg5 --Msg5--> Conectada --orden del MME--> Libre
```

- Un mensaje que no toca en el estado de la conexión se descarta y queda en el registro.
- Un Msg3 con el RNTI o la identidad de otra conexión acaba con la anterior. Nada pasa de una a otra: ni identidad, ni identificador S1AP, ni mensajes a medio enviar.
- Un módem que lleva 30 s sin contestar: se pide al MME que lo libere. Si el MME aún no lo conoce, se cierra sin más.
- Un módem sin datos (`inactividad`): se pide al MME que lo duerma. La conexión sigue abierta hasta que llega su orden; si el MME no contestó a su primer mensaje, la suelta S1AP ([avisos](paging.md)).
- Con la tabla llena (32) sale quien más lleva sin mandar el Msg5.
- El Msg4 es el mismo para todos los módems: se codifica al arrancar y el MAC lo recibe en su propio hilo.
- El NAS de subida pasa a S1AP sin copias. Con el RRC de OAI se perdía la memoria de cada mensaje de subida.

## Comprobado (22-12-2026)

- Construcción desde cero: bajada idéntica bit a bit en reposo, con accesos y con el X300 simulado.
- UE simulado: 34 casos a 25 PRB y 34 a 6 PRB, y los mismos con AddressSanitizer. A 25 PRB, los mensajes RRC y NAS y lo que recibe el MME son iguales byte a byte que con el RRC de OAI.
- `tests/fuzz_asn1.py`: 4 millones de mensajes sin accesos fuera de sitio, fugas ni valores imposibles. Encontró que un PLMN con cifras de 10 a 15 se daba por bueno; ahora se ignora.
- Tiempo de CPU y memoria, medidos por turnos con la versión anterior: sin diferencia apreciable.
- La prueba de RX OVERFLOW va a ritmo real y en WSL da a veces transmisiones tardías: 2 de 5 pasadas con este RRC y 2 de 5 con el anterior. No dice nada del RRC, pero `candidata.sh` puede fallar por eso.
- **Sin probar en el aire** con el SIM7000G.

## Lo que ya no existe

- **`cp_ciot = false`**, con seguridad AS y portadores de radio de datos (DRB). Estaba a medias y sin probar. El eNB se para al arrancar y lo dice.
- **E-RAB Setup** (portadores dedicados): se contesta que no se ha creado ninguno. Antes se mandaba una reconfiguración de LTE por un canal que NB-IoT no transmite, y el MME se quedaba esperando.
- El RRC y el MAC de teléfono, el traspaso entre celdas y las medidas de LTE.

## Requisitos anotados para las capas siguientes

- **S1AP:** los cuatro que había están resueltos en el [S1AP propio](s1ap.md). El identificador `eNB-UE-S1AP-ID` lo pone ahora el RRC.
- **MAC:** volver a pedir un Msg3 que llega mal.
