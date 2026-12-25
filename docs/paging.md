# Avisos a módems dormidos (paging)

Un módem NB-IoT pasa dormido casi todo el tiempo. Para mandarle algo, el MME lo llama y el eNB lo avisa en la única subtrama en que escucha. Hasta el 24-12-2026 el eNB descartaba esa llamada, y lo de bajada esperaba a que el módem hablara.

Son dos ajustes, **apagados por defecto** hasta probarlos con el SIM7000G. Con los dos apagados, la bajada es idéntica bit a bit a la de antes.

```
NB_IoT_ajustes = {
  inactividad = 20;   # segundos sin datos para dormir a un módem
  paging      = 1;    # avisar a los dormidos cuando los llama el MME
};
```

**Van juntos.** Sin `inactividad`, el eNB no duerme a nadie; sin `paging`, a un módem dormido no le llega nada hasta que transmite él.

**Con el SIM7000G no basta todavía:** lo que manda la norma, y lo que ese módulo ya hizo el 16-12-2026 al volver por su cuenta, es contestar con un mensaje que el fork de Open5GS rechaza. Está en [qué le falta al núcleo](#qué-le-falta-al-núcleo).

## Medidas

Todo en simulación, a 1,92 MS/s y a tiempo real: doce módems dormidos a los que Open5GS llama a la vez, con la misma señal en los dos sentidos ([cómo se mide](ue-simulado.md#contra-el-open5gs-de-verdad)). Una llamada está contestada cuando el MME acepta la respuesta del módem, y llega tarde si para entonces ya se había rendido (6 s); la acepta igual. Son de 36 a 108 llamadas por punto, con hasta ±7 puntos de margen.

| Llamadas contestadas | −4 dB | −2 | 0 | 2 | 4 o más |
|---|---|---|---|---|---|
| Valores de campo | 0 % | 0 % | 0 % | 98 %; de ellas, tarde el 44 % | 100 % |
| `msg3_mcs = 0` y `turno_sin_ack` | 3 % | 100 %; tarde el 31 % | 100 %; tarde el 22 % | 100 % | 100 % |

| Avisos que el módem lee enteros, según la señal de bajada | −4 dB | −6 | −8 | −10 |
|---|---|---|---|---|
| `paging = 1` | 94 % | 57 % | 7 % | |
| `paging = 4` | | 100 % | 100 % | 61 % |

Entre 24 y 141 avisos por punto. La señal de subida no influye en esto.

- **El aviso llega más lejos que el acceso de después,** así que `paging = 1` basta: repetirlo solo serviría si también se repitiera el RAR.
- **Contestar lleva 1,3 s** con buena señal, desde que el módem oye el aviso; el 90 % lo hace en unos 4,5 s, con los doce entrando a la vez. Antes hay que esperar a que le toque escuchar: hasta 2,6 s.
- **Con la señal desvaneciéndose** (1 Hz) y los valores de campo, se contesta el 81 % a 4 dB de media, el 92 % a 8 y el 100 % a 12. Con los dos ajustes, el 86 % a 0 dB y el 100 % desde 4. Aquí el margen llega a ±13 puntos.
- **A 7,68 MS/s va igual:** con cuatro módems, 24 de 24 llamadas contestadas, a 40 y a 4 dB y con los valores de campo.
- **A los conectados casi no los estorba.** Con 16 módems recibiendo datos, un aviso cada 2,56 s los retrasa un 2 %; cada 640 ms, un 7 %; cada 160 ms, un 36 % (`nb/pruebas/mac.cpp molestia`, media de 60 comienzos). Entrar no se retrasa nada que se pueda medir.
- **Sin [O48](correcciones.md) nada de esto valía con varios módems:** a 0 dB se contestaba el 36 % en vez del 100.

## Qué le falta al núcleo

Visto con el fork NB-IoT de Open5GS (`0efff7c8e`) entero: MME, HSS, SGW, SMF, PCRF y UPF. Nada de esto se arregla en el eNB.

| Qué pasa | Consecuencia | Dónde |
|---|---|---|
| **El MME no entiende CONTROL PLANE SERVICE REQUEST.** Es como tiene que contestar a un aviso, y como vuelve de reposo, un módem que manda sus datos por NAS (TS 24.301 5.6.1.2.2). Con cabecera de seguridad `0x5` dice «Not implemented»; con la normal, «Invalid EMM message type [77]» | El módem oye el aviso y entra, pero el MME lo echa. **El 16-12-2026 el SIM7000G ya hizo un segundo acceso con cabecera `0x5` que el MME rechazó** ([referencia](referencia-campo.md)) | `src/mme/s1ap-path.c` |
| **No entrega datos de bajada por NAS.** Su propio `NBIOT.md` lo da por pendiente, junto con lo anterior | El módem despierta y entra, pero lo que provocó la llamada no le llega. Aquí se ha medido hasta que el MME acepta la respuesta | S11-U en el MME |
| **Si las tres llamadas fallan, no vuelve a llamar a ese módem** hasta que él transmita. El SGW guarda el paquete y solo pide un aviso cuando la cola está vacía; al fallar el aviso no la vacía. Viene así de Open5GS | Un módem que un día no oye tres avisos seguidos deja de ser accesible, aunque recupere la señal | `lib/pfcp/handler.c`, `src/sgwc/s11-handler.c` |
| **eDRX:** el MME lo negocia con el módem, pero no se lo dice al eNB en el aviso | El módem escucha cada muchos segundos y el eNB lo avisa en un ciclo normal: solo coincidirían por casualidad. Dejar `mme.edrx.enabled: false` | `src/mme/s1ap-build.c` |
| **El MME se rinde a los 6 s** (tres llamadas, una cada 2 s) y el ciclo del eNB es de 2,56 s | Caben dos o tres avisos por llamada. Con poca señal convendría darle más tiempo: el doble, unos 5 s entre llamadas | T3413, en `src/mme/mme-timer.c` |

Con PSM no hay nada que arreglar: pasado su tiempo activo (T3324) el módem no escucha, y el MME lo tiene en cuenta y no lo llama (`src/mme/mme-s11-handler.c`).

## Cómo funciona

```
MME --Paging--> S1AP --cola--> MAC --DCI N2 (P-RNTI) + Paging-NB--> módem --acceso con S-TMSI--> MME
```

- **Cuándo.** El módem escucha en la subtrama 9 de la trama `IMSI mod 256` de cada ciclo de 256 (TS 36.304 7, con `nB = T`, que es lo que anuncia el SIB2). Si esa subtrama no es de bajada o la ocupa un SIB, en la primera que valga después. Es la única en la que se le avisa.
- **Qué.** Una DCI N2 y un mensaje con hasta 15 módems. Los que acaban escuchando en la misma subtrama van en el mismo mensaje; los que no caben, en el ciclo siguiente.
- **Repeticiones.** `paging = 2`, `4` u `8` repite la DCI, y el SIB2 lo anuncia. El mensaje va siempre cuatro veces más que su DCI, para que no sea él lo que se pierda.
- **Si el sitio está ocupado** por datos o por el acceso de otro módem, el aviso espera al ciclo siguiente. Si el MME repite antes de que salga, basta con uno.
- **Los que duermen.** El eNB pide al MME que duerma a quien lleva `inactividad` segundos sin datos **y, preguntado después, no tenía nada**. Con la celda llena, el que espera turno no está ocioso. La conexión sigue abierta hasta que llega la orden del MME; si ni siquiera contestó a su primer mensaje, no la conoce y el eNB la suelta él.
- Conviene `inactividad` de 10 o más: con menos, un núcleo lento puede dejar a un módem dormido a medias de registrarse.

En el registro del eNB, `AVISO a 4 5: DCI 25621-25621…` va a los módems con `IMSI mod 1024` igual a 4 y a 5.

| Pieza | Qué hace |
|---|---|
| `nb/mac/mac.hpp` | Cuándo sale cada aviso y a quién se duerme |
| `enb/openair2/RRC/NB/codec_nb.c` | El Paging-NB |
| `enb/openair3/S1AP/s1ap_nb.c` | Recibe la llamada y pide dormir a un módem (`user-inactivity`) |

## Cómo se comprobó

- **Apagados, la bajada es idéntica bit a bit** en reposo, con accesos, con el X300 simulado y con dos RX OVERFLOW, sobre una construcción desde cero. Encendidos, también, mientras no se llame a nadie. Lo que sí cambia sin encender nada son dos correcciones, [O48 y O49](correcciones.md).
- **A ritmo real** (X300 simulado, dos RX OVERFLOW) salen envíos tardíos sueltos, como otras veces en este PC, y por eso `tools/candidata.sh` acabó en error. No son de este cambio: alternando, 3, 2, 5 y 0 con la imagen nueva y 0, 12, 2 y 0 con la de antes. El tiempo real se valida en el laboratorio.
- **Batería del módem simulado:** 108 de 108 apagados (25 y 6 PRB) y 54 de 54 encendidos (6 PRB). Con el eNB bajo AddressSanitizer, otras 54 y 36 llamadas de Open5GS, sin un solo informe.
- **Planificador** (`nb/pruebas/mac.cpp`, en cada construcción): los 1024 índices, 64 avisos a la vez, varios en la misma subtrama y 300 000 subtramas al azar, con un juez aparte que calcula por su cuenta cuándo escucha cada módem. La cola entre S1AP y la radio, con ThreadSanitizer.
- **Mensajes:** el Paging que se lee, contra uno capturado al MME de Open5GS; el que se emite, contra dos escritos a mano bit a bit. Y 3,6 millones de mensajes al azar por los dos códecs, sin fallos.
- **El módem** (`nb/pruebas/nas.cpp`): cada pieza de la autenticación y de la firma, contra los vectores publicados. El resto lo decide el Open5GS de verdad: si algo no cuadra, no lo registra.

## Para probarlo en campo

1. `inactividad = 20` y `paging = 1`, y registrar el módulo.
2. A los 20 s sin datos, el eNB escribe `RNTI …: 20 s sin datos` y el MME, `UE Context Release`.
3. `ping` a la dirección del módulo. En el eNB sale `AVISO a N`, con N = `IMSI mod 1024`.
4. En menos de 5 s tiene que haber un acceso con S-TMSI. Si no lo hay, probar `paging = 4`. Si lo hay y el MME lo rechaza, es lo de la tabla de arriba.

Mejor empezar con un IMSI cuyo resto entre 256 sea impar: escucha justo en su subtrama. De los pares, y de los que dan 1, 5, 9 o 13 al dividir otra vez entre 64, la suya está ocupada y les toca la siguiente que valga; es lo que dice la norma, pero es donde un módulo podría entender otra cosa.
