# UE simulado: el eNB entero contra un módem de libro, sin radio

`tools/ue-simulado.sh IMAGEN SALIDA [normal|nack|nackdl|sordodl|sinack|rlcmalo|rrcmalo|rrcantes|mudo|desfase]` arranca el eNB de esa imagen con la configuración de campo, un MME de prueba (`tools/mme-minimo/mme_nas.py`) y, en lugar del USRP, `nb/sim/ue_simulado.cpp`: lo que el eNB transmite lo oye un UE simulado y lo que el UE transmite, con un ruido de ±1 LSB, es lo que el eNB recibe. No se emite nada ni hace falta red.

## Qué recorre

NPRACH → RAR → Msg3 → Msg4 (contención y HARQ ACK) → Msg5 con una petición NAS → Initial UE Message en el MME → NAS de bajada → respuesta NAS → Uplink NAS Transport en el MME → UE Context Release Command → RRCConnectionRelease-NB → el eNB deja de dar turnos.

Con `ICS=1` el NAS de bajada llega dentro de un Initial Context Setup Request, como en un registro con portador, y el MME tiene que recibir la respuesta del eNB.

Con `REPOSO`, además, el UE vuelve a hacer un NPRACH estando conectado porque tiene datos y no le dan turno (TS 36.321 5.4.4): Msg3 con su C-RNTI, concesión en el espacio común y el NAS nuevo hasta el MME.

Cada paso deja un hito en `ue.log`. El guion exige todos, que los NAS lleguen byte a byte en los dos sentidos, que el UE no anote ningún error, que el MME reciba el UE Context Release Complete y que en el registro del eNB conste la liberación confirmada, sin concesiones posteriores.

El UE está escrito a partir de las especificaciones (TS 36.211, 36.212, 36.213, 36.321, 36.322 y 36.331), no del código del eNB. Comprueba lo que un módem daría por hecho:

- los tiempos (medio dúplex, k0 del ACK, el NPUSCH después de la concesión);
- los tamaños de bloque que admite un Cat-NB1;
- las DCI, que solo se buscan en su espacio de búsqueda (desde el 24-12-2026, tampoco detrás de su último candidato);
- el NDI (el del Msg4 no cuenta para el C-RNTI, TS 36.321 5.3.2.2);
- los estados RLC, que tienen que llegar: si tras 2 s no hay estado de una PDU con sondeo, es un error (un módem habría llegado al máximo de retransmisiones).

## Casos

| Caso | Qué hace | Se exige |
|---|---|---|
| `normal` | El recorrido completo | Todos los hitos y la liberación |
| `nack` | El UE rechaza el primer Msg4 | El Msg4 se repite y el recorrido se completa |
| `nackdl` | El UE rechaza los primeros datos de bajada | El eNB repite el mismo bloque con el mismo NDI y el recorrido se completa |
| `sordodl` | El UE no oye el segundo bloque de datos: ni ACK ni NACK (usa `NAS_BAJADA=1400`) | Lo mismo |
| `sinack` | El ACK del Msg4 no sale al aire (enciende `TURNO_SIN_ACK=1`) | El eNB se da cuenta de que el módem está conectado y el recorrido se completa sin otro preámbulo |
| `rlcmalo` | Antes de su primer estado RLC, el UE envía seis PDU de RLC mal formadas, una por concesión (`RLC_MALO=n`: solo esa) | El eNB las descarta y el recorrido se completa en la misma conexión |
| `rrcmalo` | Tras el Msg5, el UE envía siete mensajes RRC que no tocan (respuestas a algo que nadie pidió, otro SetupComplete, uno cortado...) | El eNB los descarta, al MME solo llega lo que toca y el recorrido se completa en la misma conexión |
| `rrcantes` | Lo mismo antes del Msg5, con un NAS de subida | Lo mismo |
| `mudo` | El UE no envía el Msg3 | No hay Msg4 ni Initial UE (control negativo) |
| `desfase` | El Msg3 sale una subtrama tarde | No hay Msg4 ni Initial UE (control negativo) |

## Variables

| Variable | Efecto |
|---|---|
| `PRB` | 25 (7,68 MS/s, por defecto) o 6 (1,92 MS/s) |
| `UL_RECEPTOR` | `ambos` (por defecto), `nuevo` o `heredado`; a 1,92 MS/s solo `nuevo` (su valor por defecto) |
| `RETARDO` | Retardo de ida y vuelta de la subida, en muestras a 7,68 MS/s |
| `SEMILLA` | Otra identidad aleatoria en el Msg3 |
| `NAS_SUBIDA`, `NAS_BAJADA` | Bytes de cada NAS; los largos obligan a partir el mensaje en varios bloques |
| `ICS=1` | El MME contesta el Initial UE Message con un Initial Context Setup Request que lleva el NAS, en vez de un Downlink NAS Transport |
| `VECES` | Accesos completos seguidos, como un módem que se reinicia |
| `LIBERAR` | 1 (por defecto): el MME libera el contexto tras el NAS de subida; 2: detrás del NAS de bajada, sin esperar la respuesta; 0: no lo libera |
| `MODEMS`, `SEPARA` | Varios módems en la misma celda, que entran con tantas subtramas entre uno y otro (320; 0, todos en el mismo NPRACH). Se exige el recorrido entero a cada uno. Registros en `ue.log`, `ue2.log`... |
| `DESAPARECEN` | Con `MODEMS`: cuántos se apagan al recibir el NAS de bajada. El eNB tiene que pedir al MME que los libere, y los demás no notarlo |
| `REPOSO` | Acceso estando conectado. 1: datos nuevos cuando el eNB ya no da turnos; 2: con un NAS de bajada a medias (usar `NAS_BAJADA=1400`). No se libera |
| `PIERDE=n` | Una de cada n subidas de datos no sale al aire. El eNB la pide otra vez con el mismo NDI y el mismo tamaño, y todo tiene que llegar igual |
| `UL_EN_NPRACH=1`, `UL_ADAPTATIVA=1`, `G_CSS=4` | Las mejoras de [mac.md](mac.md), apagadas si no se piden |
| `TURNO_SIN_ACK=1` | `turno_sin_ack`: turno de subida por si el módem está conectado cuando no se oye el ACK del Msg4 ([O46](correcciones.md)) |
| `NDI_RAR=1` | Con `REPOSO=1`: el UE cuenta el Msg3 del RAR como NDI 0 (otra lectura de la norma). Se exige un acceso fallido y que el siguiente pase |
| `CAUSA=0..7` | Causa de establecimiento del Msg3 (1, `mo-Signalling`). Se exige que al MME llegue la equivalente |
| `STMSI` | 1: los accesos pares se identifican con un S-TMSI; 2: los impares (con `VECES`). Se exige que al MME llegue la identidad de cada conexión |
| `GUMMEI` | El Msg5 dice en qué MME se registró: 1, con PLMN; 2, sin él |
| `ESM=1` | El Attach Request pide el procedimiento de información ESM; al MME tiene que llegar sin esa petición |
| `SUCESO` | Algo que le pasa al MME. `cierra`, `aborta`: se cae 3 s al acabar la primera conexión; `cierradentro`, `abortadentro`: con un módem dentro; `reset`, `resetuno`; `tarde`: arranca 15 s después; `rechaza`: el primer S1 Setup; `error`; `nuevo`: un elemento desconocido ([S1AP](s1ap.md)) |
| `RLC_MALO=1..6` | Con `rlcmalo`: 1, STATUS con un CPT reservado; 2, NACK de una SN no enviada; 3, tramo que acaba antes de empezar; 4, LI mayor que la PDU; 5, LI 0; 6, tramo de 3 bytes, sin sitio para su cabecera |
| `SNR`, `SNR_UL`, `SNR_DL` | Señal en dB por tono de 15 kHz, en los dos sentidos o en uno. Con cualquiera de estas, o con las dos siguientes, hay canal ([Con mala señal](#con-mala-señal)) |
| `CFO`, `DOPPLER` | Desfase de frecuencia de la subida, en Hz, y desvanecimiento Rayleigh (0, ganancia al azar que no cambia; sin `DOPPLER`, no hay desvanecimiento) |
| `SEMILLA_CANAL` | Otro ruido y otro desvanecimiento |
| `MSG3_MCS=0..2` | `msg3_mcs`: 2, el de campo, 8 ms; 0, 32 ms, que aguanta mucha menos señal |
| `BIBLIOTECA` | El módem ya compilado, para no hacerlo en cada pasada |
| `PLAZO` | Subtramas antes de rendirse (40000) |
| `RITMO_US` | Microsegundos por subtrama (1000, tiempo real; 0, sin esperar) |
| `AJUSTES` | Más `NB_IoT_ajustes`, escritos como en el `.conf`: `AJUSTES="paging = 1; inactividad = 20;"` |
| `HERRAMIENTAS` | Imagen con `g++` y `python3`, si `IMAGEN` es la de ejecución |

En `SALIDA` quedan `ue.log` (lo que ve el UE, subtrama a subtrama), `enb.log`, `mme.log` y `enb.conf`.

## La batería

`tools/ue-bateria.sh IMAGEN SALIDA [25|6]` pasa los 54 casos y variantes y dice cuáles fallan. Tres son mensajes demasiado largos (`NAS_BAJADA=4000`, `NAS_SUBIDA=9010` e `ICS=1,NAS_BAJADA=4000`): lo correcto es que el intercambio no termine y que el eNB ni caiga ni deje informe. Con `PROCESOS=5` pasa cinco a la vez, cada uno en su contenedor y con su red. Detrás del PRB se pueden poner casos sueltos (`normal:ICS=1,VECES=2`).

```sh
HERRAMIENTAS=nextgenbiot/compilacion:22.04 tools/ue-bateria.sh nextgenbiot/enb:22.04 /tmp/bateria 25
RITMO_US=4000 SEG=600 tools/ue-bateria.sh nextgenbiot/asan /tmp/bateria-asan   # la imagen de abajo
```

## Con mala señal

Con `SNR`, `SNR_UL`, `SNR_DL`, `CFO` o `DOPPLER` el UE deja de oírlo todo. El eNB recibe la señal con ruido gaussiano (30 LSB a 7,68 MS/s, 15 a 1,92) y el módem demodula con ruido, suma las repeticiones y los reenvíos y acepta por CRC. Repite lo que se pierde como manda la norma: hasta 10 preámbulos, reenvíos HARQ, RLC con acuse (`nb/sim/ue_rlc.hpp`) y acceso con C-RNTI si no le dan turno. La SNR es Es/N0 por tono de 15 kHz, como en el [banco de subida](subida.md).

`ue.log` separa dos cosas: `ERROR`, el eNB se sale de la norma; `PERDIDA`, efecto del canal. El veredicto también cambia: no se exige que cada acceso acabe, sino que el eNB no caiga, que no haya ningún `ERROR` y que todo NAS que llega sea uno que alguien mandó. Con canal se usa solo el receptor nuevo: en `ambos`, los ACK los decide el heredado.

`tools/ue-canal.py` hace el barrido, con varios contenedores a la vez:

```sh
tools/ue-canal.py nextgenbiot/enb:22.04 /tmp/canal --snr=-2,0,2,4 --accesos 96
tools/ue-canal.py nextgenbiot/enb:22.04 /tmp/canal0 --snr=-4,-2,0 --accesos 96 MSG3_MCS=0 SNR_DL=40
```

`CORTE=3000` deja al módem sin señal en los dos sentidos durante 3 s, en cada acceso, justo al empezar los datos de bajada. Con `NAS_BAJADA=1400` se ve si la descarga sobrevive; con cortes de hasta 12 s, siempre (25-12-2026).

Va a cuatro veces el tiempo real. El MME sigue el reloj de verdad y parece más lento, así que los porcentajes valen, pero los tiempos hay que medirlos con `--ritmo 1000`.

`nb/pruebas/ue_canal.cpp` prueba sin eNB el receptor de bajada contra el transmisor real, y el RLC contra sí mismo con pérdidas. Con `curvas` da el límite del propio UE.

### Medidas (23-12-2026)

Son anteriores a `turno_sin_ack`, que viene apagado; lo que cambia con él está [más abajo](#el-turno-sin-ack-24-12-2026). Todo en simulación, con la capa de radio propia (`756522f`), a 1,92 MS/s y 96 accesos por punto (margen de hasta ±10 puntos al 95 %). «Conecta» es completar el recorrido: Msg4, NAS en los dos sentidos y sus acuses, con hasta 10 preámbulos.

Accesos que conectan, con la misma SNR en los dos sentidos y sin desvanecimiento:

| Configuración | −4 dB | −3 | −2 | −1 | 0 | 1 | 2 | 3 | 4 |
|---|---|---|---|---|---|---|---|---|---|
| Valores de campo | | | | | | 35 % | 98 % | 100 % | 100 % |
| Con las tres mejoras (`G_CSS=4`, `ul_en_nprach`, `ul_adaptativa`) | | | | | | 40 % | 93 % | 100 % | 100 % |
| `msg3_mcs = 0` | 22 % | 66 % | 90 % | 98 % | 99 % | 100 % | | | |
| `msg3_mcs = 0` y las tres mejoras | 20 % | 69 % | 84 % | 94 % | 99 % | 100 % | | | |

Con los valores de campo a 0 dB o menos no conectó ninguno de 96 (primer barrido, 48 por punto).

- **El límite de hoy es el Msg3.** Con MCS 2 se pierde el 96 % a 1 dB, el 67 % a 2 y el 13 % a 3; a 2 dB hacen falta casi 3 preámbulos de media. Con `msg3_mcs = 0` dura 32 ms en vez de 8 y conecta con unos 4 dB menos: el 90 % se alcanza a −2 dB en vez de a 1,9.
- **Con buena señal y un solo módem no se nota el coste:** a 6 dB, los mismos 1108 ms del preámbulo a la respuesta NAS. Con las tres mejoras, 660 ms en vez de 612. Con varios módems no se ha medido, y ahí el Msg3 ocupa la subida cuatro veces más tiempo.
- **Las tres mejoras no dan alcance, dan velocidad.** Los porcentajes no se distinguen dentro del margen. A 6 dB y tiempo real, el Msg4 baja de 511 a 160 ms y el NAS de 1108 a 612.
- **Con `msg3_mcs = 0`, entre −3 y −1 dB manda [O46](correcciones.md); a −4, el RAR.** En O46 el eNB no oye el ACK del Msg4 y olvida al módem. Con la bajada limpia (`SNR_DL=40`) es la causa de todos los fallos entre −3 y −1 dB.
- **En la bajada lo primero que falla es el RAR,** que va sin repetir: con la subida limpia (`SNR_UL=40`) conecta el 98 % a −3 dB y el 59 % a −4, y lo que falta es siempre el RAR.
- **El primer envío del Msg5 se pierde casi siempre a 1 dB o menos** (1000 bits en 80 ms). Entre −1 y 1 dB llega el segundo, unos 320 ms después; a −2 dB fallan los dos. `ul_adaptativa` no cambia esa concesión.

Con otros canales:

| Canal | Valores de campo | `msg3_mcs = 0` |
|---|---|---|
| Desfase de 200 Hz en la subida | 2 dB: 100 %; 3 dB: 100 % | −2 dB: 89 %; 0 dB: 99 % |
| Desvanecimiento de 1 Hz (SNR media) | 4 dB: 86 %; 8 dB: 95 %; 12 dB: 96 %; 16 dB: 100 % | 0 dB: 65 %; 4 dB: 85 %; 8 dB: 92 %; 12 dB: 98 % |
| 25 PRB (7,68 MS/s) | 2 dB: 99 %; 3 dB: 100 % | −2 dB: 88 %; 0 dB: 100 % |

Con desvanecimiento, `msg3_mcs = 0` baja los Msg3 perdidos (a 4 dB, del 44 al 13 %), pero apenas conectan más: casi todo lo que falla es O46.

**Comprobaciones de la medida.** El Msg3 se pierde en el lazo como en el receptor suelto con la misma señal (a 3 dB, entre el 13 y el 20 % según la tanda, frente al 18-21 %). Ninguna tanda final dio un `ERROR` del eNB ni un NAS cambiado. En los 497 accesos que se quedaron conectados y sin turnos, el eNB no había oído el ACK del Msg4 (O46). Las tres primeras configuraciones se midieron tres veces: con 24 eNB a la vez, dos tandas se descartaron por [O47](correcciones.md), porque el equipo se retrasaba y se atascaban conexiones con buena señal; con 12 salió limpia. `ue-canal.py` lo detecta y avisa.

### El turno sin ACK (24-12-2026)

`turno_sin_ack` corrige [O46](correcciones.md): cuando el eNB no oye el ACK del Msg4, da un turno al módem por si ya está conectado. Mismo canal, mismas semillas y 96 accesos por punto. La columna de antes es la del 23-12; repetidos dos puntos con el UE de ahora y el ajuste apagado, dan lo mismo (90 % a −2 dB; 86 % con desvanecimiento a 4 dB, antes 85). Accesos que conectan, sin el ajuste → con él:

| `msg3_mcs = 0` | −5 dB | −4 | −3 | −2 | −1 | 0 |
|---|---|---|---|---|---|---|
| Misma señal en los dos sentidos | | 22 → 29 % | 66 → 94 % | 90 → 100 % | 98 → 100 % | 99 → 100 % |
| Bajada limpia (`SNR_DL=40`) | 29 → 88 % | 61 → 100 % | 83 → 100 % | 85 → 100 % | 99 → 100 % | |
| Subida limpia (`SNR_UL=40`) | | 59 → 60 % | 98 → 99 % | 100 → 100 % | | |
| Con las tres mejoras | | | 69 → 91 % | 84 → 100 % | 94 → 100 % | |

| Desvanecimiento de 1 Hz (SNR media) | 0 dB | 4 | 8 | 12 |
|---|---|---|---|---|
| `msg3_mcs = 0` | 65 → 94 % | 85 → 100 % | 92 → 100 % | 98 → 100 % |
| Valores de campo | | 86 → 98 % | 95 → 100 % | 96 → 100 % |

- **El 90 % de los accesos se alcanza a −3 dB en vez de a −2.** Por debajo manda el RAR, que va sin repetir.
- **Con los valores de campo ayuda cuando la señal se desvanece.** Sin desvanecimiento lo que falla ahí es el Msg3, y eso no cambia.
- **Con cuatro módems a la vez** (384 accesos, desvanecimiento, 4 dB) conecta el 99,7 % en vez del 88. Esta medida y la siguiente son anteriores a [O48](correcciones.md): desde entonces, con poca señal, varios módems a la vez van más rápido. Sin el ajuste, además, algunos módems comparten RNTI; con él, ninguno.
- **Lo que cuesta:** a 1 dB y con cuatro módems, nada que se pueda medir (640 ms hasta el Msg4 en los dos casos). Con desvanecimiento y cuatro módems, el Msg4 tarda un 3 % más de media (1383 ms frente a 1340); la mediana sube de 960 a 1151 ms, menos que un periodo del espacio común (256 ms). Los tiempos son a cuatro veces el real: sirven para comparar.
- **Sigue sin conectar algún módem suelto** (4 de 2592 accesos): perdió los turnos y tampoco consiguió volver a entrar en diez preámbulos.

## Contra el Open5GS de verdad

Los [avisos a módems dormidos](paging.md) no tendría sentido probarlos con un MME de mentira. `tools/ue-avisos.py` pone detrás del eNB el fork NB-IoT de Open5GS entero (MME, HSS, SGW, SMF, PCRF y UPF), con 64 abonados de prueba, y delante, módems con NAS de verdad (`nb/sim/ue_nas.hpp`): se registran con su autenticación, comprueban la firma de lo que manda la red, se duermen cuando los sueltan y solo escuchan en su subtrama. Llevan los datos dentro del NAS, como el SIM7000G: devuelven los pings que les llegan y mandan los suyos.

```sh
tools/nucleo.sh                                                # la red, en una imagen; una vez, unos 3 minutos
tools/ue-avisos.py nextgenbiot/enb:22.04 /tmp/avisos           # con buena señal
tools/ue-avisos.py nextgenbiot/enb:22.04 /tmp/avisos2 --snr=4,2,0,-2 --ajustes "msg3_mcs = 0; turno_sin_ack = true;"
```

- **Cada ronda** hace ping a todos los módems dormidos. El MME los llama, el eNB los avisa y cada uno tiene que volver a entrar y devolver el ping. Al final, cada módem entra por su cuenta y manda el suyo a la red.
- **Una fila por señal, cada una con su propia red.** Separa los avisos oídos, los leídos, las llamadas contestadas y los pings que vuelven, con lo que tardan: así se ve si falla el aviso, el acceso de después o los datos.
- **A tiempo real,** porque el MME cuenta en segundos de verdad. De uno a cuatro minutos, con todas las señales a la vez.
- **Acaba con error** si con 10 dB o más y sin desvanecimiento queda alguna llamada sin contestar o algún ping sin volver, si el eNB se cae o si se sale de la norma.
- `--pings 4 --cada 4` manda más pings a cada módem en cada ronda: el primero lo pilla dormido, y los demás, todavía conectado. `--bytes` cambia su tamaño y `--espera`, cuánto se aguarda la respuesta.
- `--ue NB_UE_RAI=1` hace que los módems digan cuándo han terminado, y la red los suelta en cuanto pueden dormir.
- `--service-request` contesta al modo de LTE. Sirve para comparar: el MME lo acepta, pero los datos no llegan, porque el eNB no lleva portadores de radio.

**El MME, solo:** `tools/nucleo-banco.py` lo prueba sin radio y sin nuestro eNB, con módems escritos aparte sobre pycrate, para que un error nuestro no se tape con otro igual. Comprueba lo que hace un módem sano, lo que hay que rechazar sin que el de verdad lo note, los mensajes de siempre cortados en cada byte y miles de mensajes estropeados. Con los cortados aparecieron el 25-12-2026 dos caídas del MME, que ya venían de Open5GS: bastaba un SERVICE REQUEST de menos de 4 bytes, sin firma. Están corregidas en el fork.

```sh
tools/nucleo-banco.py nextgenbiot/nucleo /tmp/banco            # todo, sin cifrar y con EEA2: un minuto y medio
tools/nucleo-banco.py nextgenbiot/nucleo /tmp/banco2 aviso malos --eea 2
```

`tools/mme-minimo` se queda para la batería y para lo que un MME sano no hace: caerse, reiniciarse o mandar errores.

## Con AddressSanitizer

`docker/asan/Dockerfile` compila el eNB entero con AddressSanitizer a partir de la imagen de compilación. Se pasa con `RITMO_US=4000` (es más lento) y cualquier fallo de memoria hace fallar el caso y deja su informe en `SALIDA`:

```sh
docker build -f docker/asan/Dockerfile --build-arg BASE=nextgenbiot/compilacion:22.04 -t nextgenbiot/asan docker/asan
RITMO_US=4000 tools/ue-simulado.sh nextgenbiot/asan /tmp/ue-asan
```

Así aparecieron [O34, O35 y parte de O39](correcciones.md).

## Lo que no prueba

- **La batería va con canal ideal.** La mala señal se mide aparte ([arriba](#con-mala-señal)) y sin interferencia, sin varios trayectos y sin desfase de frecuencia en la bajada.
- **La sensibilidad de la bajada es la de nuestro UE,** no la del SIM7000G. Sirve para comparar configuraciones, no para prometer una cobertura. La de la subida sí es la del receptor del eNB, pero sin la cadena de radio.
- **Tras el Msg4, el UE solo busca en su propio espacio (USS).** Si el eNB repite el Msg4 porque no oyó el ACK, no lo atiende. Un módem real podría hacer otra cosa; con `turno_sin_ack` el eNB atiende los dos casos.
- **Un solo UE, cobertura normal.** Sin CE1 ni CE2, sin repeticiones altas, sin seguridad AS ni portadoras de datos.
- **No es un SIM7000G.** El UE es nuestra lectura de la norma: que el módulo real se comporte igual sigue por demostrar en campo (`referencia-campo.md`).
- El MME de la batería acepta cualquier NAS: no autentica ni valida. Eso se prueba [con el de verdad](#contra-el-open5gs-de-verdad).
- **El UE espera su turno.** El eNB no da subida hasta terminar una ráfaga de bajada (con un NAS de 1400 bytes, el estado RLC esperó 2 s). Un módem real puede pedirla antes con un NPRACH; ese caso solo se prueba forzándolo (`REPOSO=2`).
