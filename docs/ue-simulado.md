# UE simulado: el eNB entero contra un módem de libro, sin radio

`tools/ue-simulado.sh IMAGEN SALIDA [normal|nack|nackdl|sordodl|rlcmalo|rrcmalo|rrcantes|mudo|desfase]` arranca el eNB de esa imagen con la configuración de campo, un MME de prueba (`tools/mme-minimo/mme_nas.py`) y, en lugar del USRP, `nb/sim/ue_simulado.cpp`: lo que el eNB transmite lo oye un UE simulado y lo que el UE transmite, con un ruido de ±1 LSB, es lo que el eNB recibe. No se emite nada ni hace falta red.

## Qué recorre

NPRACH → RAR → Msg3 → Msg4 (contención y HARQ ACK) → Msg5 con una petición NAS → Initial UE Message en el MME → NAS de bajada → respuesta NAS → Uplink NAS Transport en el MME → UE Context Release Command → RRCConnectionRelease-NB → el eNB deja de dar turnos.

Con `ICS=1` el NAS de bajada llega dentro de un Initial Context Setup Request, como en un registro con portador, y el MME tiene que recibir la respuesta del eNB.

Con `REPOSO`, además, el UE vuelve a hacer un NPRACH estando conectado porque tiene datos y no le dan turno (TS 36.321 5.4.4): Msg3 con su C-RNTI, concesión en el espacio común y el NAS nuevo hasta el MME.

Cada paso deja un hito en `ue.log`. El guion exige todos, que los NAS lleguen byte a byte en los dos sentidos, que el UE no anote ningún error, que el MME reciba el UE Context Release Complete y que en el registro del eNB conste la liberación confirmada, sin concesiones posteriores.

El UE está escrito a partir de las especificaciones (TS 36.211, 36.212, 36.213, 36.321, 36.322 y 36.331), no del código del eNB. Comprueba lo que un módem daría por hecho:

- los tiempos (medio dúplex, k0 del ACK, el NPUSCH después de la concesión);
- los tamaños de bloque que admite un Cat-NB1;
- las DCI, que solo se buscan en su espacio de búsqueda;
- el NDI (el del Msg4 no cuenta para el C-RNTI, TS 36.321 5.3.2.2);
- los estados RLC, que tienen que llegar: si tras 2 s no hay estado de una PDU con sondeo, es un error (un módem habría llegado al máximo de retransmisiones).

## Casos

| Caso | Qué hace | Se exige |
|---|---|---|
| `normal` | El recorrido completo | Todos los hitos y la liberación |
| `nack` | El UE rechaza el primer Msg4 | El Msg4 se repite y el recorrido se completa |
| `nackdl` | El UE rechaza los primeros datos de bajada | El eNB repite el mismo bloque con el mismo NDI y el recorrido se completa |
| `sordodl` | El UE no oye el segundo bloque de datos: ni ACK ni NACK (usa `NAS_BAJADA=1400`) | Lo mismo |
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
| `NDI_RAR=1` | Con `REPOSO=1`: el UE cuenta el Msg3 del RAR como NDI 0 (otra lectura de la norma). Se exige un acceso fallido y que el siguiente pase |
| `CAUSA=0..7` | Causa de establecimiento del Msg3 (1, `mo-Signalling`). Se exige que al MME llegue la equivalente |
| `STMSI` | 1: los accesos pares se identifican con un S-TMSI; 2: los impares (con `VECES`). Se exige que al MME llegue la identidad de cada conexión |
| `GUMMEI` | El Msg5 dice en qué MME se registró: 1, con PLMN; 2, sin él |
| `ESM=1` | El Attach Request pide el procedimiento de información ESM; al MME tiene que llegar sin esa petición |
| `SUCESO` | Algo que le pasa al MME. `cierra`, `aborta`: se cae 3 s al acabar la primera conexión; `cierradentro`, `abortadentro`: con un módem dentro; `reset`, `resetuno`; `tarde`: arranca 15 s después; `rechaza`: el primer S1 Setup; `error`; `nuevo`: un elemento desconocido ([S1AP](s1ap.md)) |
| `RLC_MALO=1..6` | Con `rlcmalo`: 1, STATUS con un CPT reservado; 2, NACK de una SN no enviada; 3, tramo que acaba antes de empezar; 4, LI mayor que la PDU; 5, LI 0; 6, tramo de 3 bytes, sin sitio para su cabecera |
| `PLAZO` | Subtramas antes de rendirse (40000) |
| `RITMO_US` | Microsegundos por subtrama (1000, tiempo real; 0, sin esperar) |
| `HERRAMIENTAS` | Imagen con `g++` y `python3`, si `IMAGEN` es la de ejecución |

En `SALIDA` quedan `ue.log` (lo que ve el UE, subtrama a subtrama), `enb.log`, `mme.log` y `enb.conf`.

## La batería

`tools/ue-bateria.sh IMAGEN SALIDA [25|6]` pasa los 51 casos y variantes y dice cuáles fallan. Tres son mensajes demasiado largos (`NAS_BAJADA=4000`, `NAS_SUBIDA=9010` e `ICS=1,NAS_BAJADA=4000`): lo correcto es que el intercambio no termine y que el eNB ni caiga ni deje informe. Con `PROCESOS=5` pasa cinco a la vez, cada uno en su contenedor y con su red. Detrás del PRB se pueden poner casos sueltos (`normal:ICS=1,VECES=2`).

```sh
HERRAMIENTAS=nextgenbiot/compilacion:22.04 tools/ue-bateria.sh nextgenbiot/enb:22.04 /tmp/bateria 25
RITMO_US=4000 SEG=600 tools/ue-bateria.sh nextgenbiot/asan /tmp/bateria-asan   # la imagen de abajo
```

## Con AddressSanitizer

`docker/asan/Dockerfile` compila el eNB entero con AddressSanitizer a partir de la imagen de compilación. Se pasa con `RITMO_US=4000` (es más lento) y cualquier fallo de memoria hace fallar el caso y deja su informe en `SALIDA`:

```sh
docker build -f docker/asan/Dockerfile --build-arg BASE=nextgenbiot/compilacion:22.04 -t nextgenbiot/asan docker/asan
RITMO_US=4000 tools/ue-simulado.sh nextgenbiot/asan /tmp/ue-asan
```

Así aparecieron [O34, O35 y parte de O39](correcciones.md).

## Lo que no prueba

- **El canal es ideal.** Sin desvanecimiento, sin error de frecuencia, sin interferencia y con relación señal/ruido alta. No dice nada de la sensibilidad del receptor.
- **Un solo UE, cobertura normal.** Sin CE1 ni CE2, sin repeticiones altas, sin seguridad AS ni portadoras de datos.
- **No es un SIM7000G.** El UE es nuestra lectura de la norma: que el módulo real se comporte igual sigue por demostrar en campo (`referencia-campo.md`).
- El MME de prueba acepta cualquier NAS: no autentica ni valida.
- **El UE espera su turno.** El eNB no da subida hasta terminar una ráfaga de bajada (con un NAS de 1400 bytes, el estado RLC esperó 2 s). Un módem real puede pedirla antes con un NPRACH; ese caso solo se prueba forzándolo (`REPOSO=2`).
