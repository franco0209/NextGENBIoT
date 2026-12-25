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

**Hace falta el fork de Open5GS con `mme.gtpu`** (R11 a R13 de su `NBIOT.md`). El SIM7000G contesta al aviso con CONTROL PLANE SERVICE REQUEST y lleva sus datos dentro del NAS; sin ese ajuste el MME lo rechaza, como pasó el 16-12-2026 ([referencia](referencia-campo.md)). Con él, el ping a un módem dormido llega y vuelve.

## Medidas

Todo en simulación, a 1,92 MS/s y a tiempo real: módems dormidos a los que se hace un ping a la vez, con el eNB entero y Open5GS detrás ([cómo se mide](ue-simulado.md#contra-el-open5gs-de-verdad)). El tiempo cuenta desde que sale el ping hasta que vuelve, con lo que tarda el módem en escuchar (hasta 2,6 s) incluido.

| Pings que vuelven, con doce módems | −4 dB | −2 | 0 | 2 | 4 | 10 | 40 |
|---|---|---|---|---|---|---|---|
| Valores de campo | | | 3 % | 92 % | 100 % | 100 % | 100 % |
| Cuánto tardan: la mitad; el 90 % | | | | 5,0 s; 10,2 | 5,8 s; 7,1 | 5,1 s; 7,1 | 5,6 s; 7,0 |
| `msg3_mcs = 0` y `turno_sin_ack` | 22 % | 100 % | 100 % | 100 % | 100 % | 100 % | |
| Cuánto tardan: la mitad; el 90 % | 7,1 s; 13,2 | 10,0 s; 12,3 | 6,7 s; 8,6 | 6,1 s; 7,4 | 5,8 s; 7,3 | 5,7 s; 7,3 | |

La misma señal en los dos sentidos. Son 36 pings por punto: el margen es de ±5 puntos donde vuelven todos, ±9 a 2 dB y ±13 a −4.

| Módems a la vez, con buena señal y los valores de campo | 1 | 2 | 4 | 8 | 12 | 20 |
|---|---|---|---|---|---|---|
| Pings que vuelven | 12 de 12 | 16 de 16 | 24 de 24 | 32 de 32 | 36 de 36 | 60 de 60 |
| La mitad, en menos de | 2,0 s | 3,5 s | 3,9 s | 4,7 s | 5,6 s | 8,9 s |
| El 90 %, en menos de | 3,8 s | 4,4 s | 4,5 s | 5,8 s | 7,0 s | 10,9 s |

Si los módems avisan de que han terminado (`NB_UE_RAI=1`), con 1, 4 y 12 también vuelven todos y tardan lo mismo; la conexión se suelta antes.

- **Hasta el 25-12-2026 no era así:** con doce módems volvían dos pings de cada tres. Era nuestro planificador ([O50](correcciones.md)).
- **El aviso llega más lejos que el acceso de después,** así que `paging = 1` basta: repetirlo solo serviría si también se repitiera el RAR.

| Avisos que el módem lee enteros, según la señal de bajada | −4 dB | −6 | −8 | −10 |
|---|---|---|---|---|
| `paging = 1` | 94 % | 57 % | 7 % | |
| `paging = 4` | | 100 % | 100 % | 61 % |

Entre 24 y 141 avisos por punto (24-12-2026). La señal de subida no influye en esto.

- **Con la señal desvaneciéndose** (1 Hz) y los valores de campo, se contesta el 81 % de las llamadas a 4 dB de media, el 92 % a 8 y el 100 % a 12. Con los dos ajustes, el 86 % a 0 dB y el 100 % desde 4. Aquí el margen llega a ±13 puntos, y es anterior a O50.
- **A 7,68 MS/s va igual:** con cuatro módems, 24 de 24 llamadas contestadas, a 40 y a 4 dB y con los valores de campo.
- **A los conectados casi no los estorba.** Con 16 módems recibiendo datos, un aviso cada 2,56 s los retrasa un 2 %; cada 640 ms, un 7 %; cada 160 ms, un 36 % (`nb/pruebas/mac.cpp molestia`, media de 60 comienzos). Entrar no se retrasa nada que se pueda medir.
- **Sin [O48](correcciones.md) nada de esto valía con varios módems:** a 0 dB se contestaba el 36 % en vez del 100.

## Qué le falta al núcleo

Visto con el fork NB-IoT de Open5GS entero: MME, HSS, SGW, SMF, PCRF y UPF. Nada de esto se arregla en el eNB.

| Qué pasa | Consecuencia | Dónde |
|---|---|---|
| **Si las tres llamadas fallan, no vuelve a llamar a ese módem** hasta que él transmita. El SGW guarda el paquete y solo pide un aviso cuando la cola está vacía; al fallar el aviso no la vacía. Viene así de Open5GS | Un módem que un día no oye tres avisos seguidos deja de ser accesible, aunque recupere la señal. Cuando transmite, recibe lo guardado | `lib/pfcp/handler.c`, `src/sgwc/s11-handler.c` |
| **El MME obedece los mensajes de sesión (ESM) con la firma mala o sin firma,** como el de desconectarse de la red. Viene así de Open5GS. Los datos por NAS sí se comprueban | Quien hable en nombre de un módem puede cortarle los datos | `src/mme/s1ap-path.c`, `src/mme/mme-sm.c` |
| **Un módem registrado puede tumbar el MME o el SMF** con un solo mensaje: el MME, con un DEACTIVATE EPS BEARER CONTEXT ACCEPT que nadie le ha pedido; el SMF, al pedir cambiar un portador con un filtro cortado. Viene así de Open5GS | Se corta el servicio de toda la red. Sin comprobar si puede hacerlo alguien sin las claves de un abonado | `src/mme/mme-gtp-path.c`, `lib/gtp/v2/types.c` |
| **El SGW se cayó una vez** en las pruebas del banco, con el PC muy cargado y AddressSanitizer. No se repitió en tres pasadas con el PC libre. Causa sin buscar | Se corta el servicio de toda la red | `src/sgwc/sxa-handler.c` |
| **eDRX:** el MME lo negocia con el módem, pero no se lo dice al eNB en el aviso | El módem escucha cada muchos segundos y el eNB lo avisa en un ciclo normal: solo coincidirían por casualidad. Dejar `mme.edrx.enabled: false` | `src/mme/s1ap-build.c` |
| **El MME se rinde a los 6 s** (tres llamadas, una cada 2 s) y el ciclo del eNB es de 2,56 s | Caben dos o tres avisos por llamada. Con poca señal convendría darle más tiempo: el doble, unos 5 s entre llamadas | T3413, en `src/mme/mme-timer.c` |

Con PSM no hay nada que arreglar: pasado su tiempo activo (T3324) el módem no escucha, y el MME lo tiene en cuenta y no lo llama (`src/mme/mme-s11-handler.c`). Lo que le llega mientras tanto se le entrega en cuanto vuelve.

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

En la PC del laboratorio, el núcleo y los ajustes ya van preparados: es la sesión D de la [guía de campo](sesion-campo.md). A mano:

1. En el MME, `mme.gtpu` con una dirección que alcance el SGW-U. En el eNB, `inactividad = 20` y `paging = 1`. Registrar el módulo.
2. A los 20 s sin datos, el eNB escribe `RNTI …: 20 s sin datos` y el MME, `UE Context Release`.
3. `ping` a la dirección del módulo. En el eNB sale `AVISO a N`, con N = `IMSI mod 1024`.
4. En menos de 5 s tiene que haber un acceso con S-TMSI y volver el ping. Si no hay acceso, probar `paging = 4`. Si lo hay y el MME lo rechaza, mirar que tenga `mme.gtpu` puesto y el eNB en `mme.nbiot.enb_id`.

Mejor empezar con un IMSI cuyo resto entre 256 sea impar: escucha justo en su subtrama. De los pares, y de los que dan 1, 5, 9 o 13 al dividir otra vez entre 64, la suya está ocupada y les toca la siguiente que valga; es lo que dice la norma, pero es donde un módulo podría entender otra cosa.
