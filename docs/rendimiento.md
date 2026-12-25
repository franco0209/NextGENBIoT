# Tiempo real: cuánto tarda el hilo de radio y qué se ha acelerado

## Estabilidad del X300 simulado en WSL2 (21-12-2026)

Con la candidata `ul192`, la radio a 7,68 MS/s y dos cortes de recepción a los 6,5 y 9 s,
pasó una ejecución completa de `tools/verificar-imagen.sh`. Al repetir en serie el caso
`desborde` de 22 s con el simulador que registra el retraso, hubo 2, 0 y 21 fallos.
En las tres pruebas se recuperó la recepción dos veces y las huellas comparadas
coincidieron bit a bit. El simulador registra solo los primeros 20 fallos por ejecución.

En la tercera prueba hubo retrasos antes del primer corte y unos 618 ms después de
volver las muestras del segundo. En esta última ráfaga el retraso bajó de 15 448 a
1051 µs en 17 intervalos de 1 ms.

Con `RADIO=x300 SIN_RITMO=0 PERFIL=1` se alternaron dos controles sin cortes y
dos ejecuciones con cortes de 26 s cada una. Las cuatro pasaron. En un control de
120 s **sin cortes** hubo 20 envíos tardíos y los 106 357 bloques comparados
coincidieron. Durante cinco intervalos consecutivos el retraso creció de 1137 a
10 587 µs. El hilo acumuló 16 312 µs de CPU en 16 661 µs de reloj, sin cambios
de contexto registrados ni esperas en nanosleep. El fallo se reproduce sin
RX OVERFLOW. La contabilidad del invitado no distingue con certeza entre trabajo
del hilo y pausas de la CPU virtual.

Las líneas `[PERFIL]` de `enb.log` cubren los intervalos entre envíos consecutivos
del mismo hilo si superan 2 ms o si el envío llega tarde. En µs, `rx` incluye
`nanosleep`, `pedido` suma las esperas solicitadas y `tx` mide el procesamiento
simulado del bloque anterior, incluida su huella. El resto del intervalo incluye
el controlador, el eNB y la propia instrumentación. Un retraso negativo indica
el margen que quedaba. Los tiempos corresponden a la radio simulada a 7,68 MS/s.

### Qué retrasa los envíos

* **Escritura de huellas.** En el envío 17 026 medimos 14 173 µs entre envíos,
  14 090 µs en la transmisión simulada anterior, 190 µs de CPU y un cambio
  voluntario de contexto. La línea 17 025 seguía a 20 480 bytes escritos desde
  el último vaciado, justo en el límite de un búfer de 4096 bytes. Es un indicio
  de bloqueo en la escritura. Para comprobar el mecanismo se introdujo en dos
  copias de prueba una espera de 14 ms antes de escribir cada línea múltiplo
  de 2000. En 25 s de reposo con cortes a 6,5 y 9 s hubo ocho esperas por copia.
  Con escritura directa hubo 110 fallos y con la cola, cero. Ambas recuperaron
  los dos cortes y coincidieron bit a bit con la referencia.
* **Ejecución irregular en WSL2.** En dos ejecuciones sin cortes, alrededor del
  segundo 36 del reloj simulado, otro proceso de WSL2 en otra CPU virtual tardó
  hasta 592 y 714 µs en hacer 25 000 iteraciones aritméticas que normalmente
  tardaban menos de 100 µs. En el segundo caso un intervalo del eNB de 5303 µs
  consumió 698 605 instrucciones de usuario frente a una mediana de 679 182.
  Medimos con perf_event_open en una copia de diagnóstico, descartando los
  primeros 100 envíos por el coste de abrir los contadores. La ralentización
  afecta también a trabajo ajeno al eNB. Estas medidas no identifican el
  componente del anfitrión o del invitado responsable.
* **Espera de recepción.** Con la cola y sin inyección de fallos, en 65 s hubo
  12 envíos tardíos cerca del segundo 36 y otros 29 después de una espera de
  27 149 µs para una petición de 38 µs. El intervalo duró 27 375 µs con 289 µs
  de CPU. Los 51 323 bloques comparados fueron idénticos.

Con reloj real, el simulador guarda hasta 8192 huellas en una cola y un hilo
separado las escribe en orden. Si se llena, la prueba registra un fallo. Al
cerrar se vacía la cola antes de publicar el resultado. En modo acelerado se
mantiene la escritura directa. No se ha cambiado el plazo de transmisión.

Un solo hilo lee la radio, procesa la subida, planifica, modula la bajada y transmite. Tiene **1 ms por subtrama**. Si se pasa, la siguiente lectura llega tarde y las muestras se acumulan. El envío sale con 4 subtramas de adelanto, así que un retraso de más de unos 3 ms llega tarde al USRP.

### Qué viene de fix21 y qué se reproduce sin radio (21-12-2026)

Se recompiló el eNB importado en `2f1dc0c` (Narrowcast `8bb4c94`, fix21)
con el CMake y el generador S1AP para Python 3 de E3b, sin `nb_ajustes`.
Se usaron el controlador de `ul192`, UHD 4.10, X300 simulado a ritmo real,
CPU 12–15, reposo y sin cortes. No se probó OAI sin los parches de Narrowcast
ni el USRP físico. El detector por correlación de fix21 lo añadió Narrowcast.

En copias de diagnóstico se contaron las instrucciones de usuario entre
envíos. Se excluyeron los 100 primeros envíos por la apertura de los contadores.
Una ráfaga es una serie de envíos tardíos consecutivos. En esta configuración
la ventana NPRACH empieza en la subtrama 8 y se procesa cinco subtramas después,
de modo que afecta al envío 14 y luego cada 320 envíos (numeración desde 1).

| eNB | Envíos tardíos tras el arranque | Ráfagas | Ráfagas que empiezan en NPRACH |
|---|---:|---:|---:|
| fix21, 78 s | 177 | 13 | 10 |
| Actual, 78 s | 12 | 2 | 0 |
| fix21 con solo el detector de `c950c96`, 55 s | 176 | 4 | 0 |
| fix21, 55 s | 45 | 14 | 12 |

En las dos pruebas de 55 s, la mediana de instrucciones por intervalo
con NPRACH pasó de 14 144 274 a 2 746 309 al sustituir solo
`nprach_NB_IoT.c` (hoy `nb/radio/nprach.h`). La mediana entre envíos bajó de 2613 a 1240 µs.
Las 143 ventanas medidas con el detector optimizado llegaron a tiempo
y coincidieron los 40 768 bloques comunes de la comparación desde la
muestra 38 400 000. Las cuatro ráfagas restantes incluyen una espera de
73 995 µs para una petición de 35 µs. Por eso contar solo bloques tardíos
confunde el número de incidentes con la duración de cada uno.

En dos pruebas adicionales de 69 s del eNB actual se midió la escritura
de cada registro de `trace_nb`. Ninguna superó 200 µs. Tras los primeros
100 envíos hubo tres ráfagas con el archivo en el sistema de archivos
del contenedor y dos con `/tmp` en tmpfs. En la primera prueba se pidieron
41 µs de espera en recepción y transcurrieron 6873 µs en una sola espera.
Los 55 368 bloques comunes coincidieron. Estas pruebas no identifican
el origen de todas las pausas ni demuestran una tasa de fallos en campo.

### Control del reloj sin eNB

`tools/radio-falsa/plazos.c` pide al reloj monotónico una activación cada
milisegundo y mide la demora antes de procesar nada. El margen de 2993,49 µs
corresponde a la configuración de 7,68 MS/s y adelanto de 4 subtramas, menos
la recepción del bloque y 50 muestras de avance. Devuelve 0 si cumple todos
los plazos, 1 si pierde alguno y 2 ante un error. No usa UHD ni simula la
carga de trabajo. Una pasada limpia no garantiza que el eNB cumpla el plazo.

```sh
gcc -std=c11 -Wall -Wextra -Werror -O2 tools/radio-falsa/plazos.c -o /tmp/plazos
taskset -c 12-15 /tmp/plazos 65
docker run --rm --network none --cpuset-cpus 12-15 --cap-add SYS_NICE \
  -v /tmp/plazos:/plazos:ro --entrypoint chrt nextgenbiot/ejecucion:ul192 -f 99 /plazos 65
```

Resultados en WSL2, una ejecución de cada variante sin eNB en marcha:

| Control en CPU 12–15 | Plazos | Tardíos | Ráfagas | Demora máxima |
|---|---:|---:|---:|---:|
| Proceso normal de WSL2 | 65 000 | 0 | 0 | 866 µs |
| Contenedor de ejecución, FIFO 99 | 65 000 | 657 | 5 | 220 799 µs |

Se verificaron la afinidad efectiva y la clase FIFO 99 con el proceso en
marcha. Una pausa larga puede consumir muchos plazos consecutivos. El control
solo necesita el reloj de Linux para perderlos. Las pruebas fueron sucesivas
y cambiaron tanto el contenedor como la política de planificación. No permiten
atribuir las pausas a Docker, FIFO, WSL2 ni Windows por separado.

Para separar esos factores se ejecutaron los cuatro controles a la vez
en cuatro rondas de 32 s sin eNB. Cada proceso se fijó a una CPU lógica
distinta de 12 a 15 y se rotó una posición por ronda. La copia de diagnóstico
guardó en memoria el intervalo del primer despertar tardío de cada ráfaga.

| Entorno | Política | Tardíos de 128 000 | Ráfagas | Demora máxima |
|---|---|---:|---:|---:|
| WSL2 | Normal | 2 | 1 | 4219 µs |
| WSL2 | FIFO 99 | 0 | 0 | 1114 µs |
| Docker en WSL2 | Normal | 2 | 2 | 3712 µs |
| Docker en WSL2 | FIFO 99 | 0 | 0 | 748 µs |

Las tres ráfagas ocurrieron en rondas distintas. Basta un proceso de WSL2
fuera del contenedor para observar una demora superior al margen. Los ceros
de FIFO 99 en estas rondas no garantizan el plazo en otras ejecuciones.

### Cruce con el eNB en reposo

En 125 s de ejecución de `ul192` sin cortes, con X300 simulado a ritmo real,
CPU 12–15 y perfil activo, hubo 8 envíos tardíos de 116 333. El primero
(221 µs de retraso) quedó fuera del perfil de intervalos. Otros cinco fueron
consecutivos cerca de 17,958 s y dos cerca de 36,471 s, con un envío puntual
entre ambos. No hubo más hasta el final. Los 111 337 bloques comunes con
O8 desde la muestra 38 400 000 coincidieron bit a bit.

Se registró el desfase del reloj simulado con CLOCK_MONOTONIC al ajustar
la hora de la radio. Tres procesos normales de WSL2 en CPU 2, 6 y 10
midieron despertares durante 145 s. El intervalo de 7,737 ms que inició
la ráfaga de cinco envíos se solapó unos 0,96 ms con un despertar tardío
en CPU 2. Ninguno de los dos retrasos cerca de 36,471 s coincidió con un
despertar fuera de margen en esos controles. No se demuestra una pausa
global ni una causa común para todos los retrasos.

Conviene conservar la detección de envíos tardíos y repetir en Linux nativo
con la configuración de campo antes de modificar la planificación del eNB.
La igualdad de las muestras no garantiza su entrega a tiempo al USRP.

### Envíos tardíos antes y después de 1,92 MS/s

Con la imagen construida desde cero que integra 1,92 MS/s, `verificar-imagen.sh`
terminó con error en `desborde` a 7,68 MS/s: 2 envíos tardíos (337 y 1055 µs),
antes del primer corte. La bajada fue idéntica y se recuperaron los dos cortes.
La imagen anterior no tuvo ninguno en una pasada. Para saber si era una
regresión se ejecutó el mismo caso con cuatro eNB a la vez, dos por imagen y cada
uno en cuatro CPU propias, en dos rondas con las CPU intercambiadas y `PERFIL=1`.

| Imagen | Pasadas | Con envíos tardíos | Ráfagas | Envíos tardíos |
|---|---:|---:|---:|---:|
| Con 1,92 MS/s | 4 | 1 | 1 | 1 |
| Anterior | 4 | 1 | 1 | 3 |

Las ocho bajadas fueron idénticas a O8 y todas se recuperaron de los dos cortes.
Ningún envío tardío siguió a una ventana NPRACH, que es lo que cambió. Un
intervalo de más de 2 ms sí: el de la primera ventana tras arrancar, con la imagen
nueva (2420 µs, con 1409 µs de margen). Esa primera ventana cuesta más que las
siguientes con las dos imágenes: 1005 y 1033 µs de CPU con la nueva y 998 y
1047 µs con la anterior, en modo acelerado. Cuatro de los intervalos largos tuvieron más de 1,5 ms fuera de la recepción y el envío
simulados, tres con la imagen nueva y uno con la anterior.

El trabajo por subtrama no lo explica. En modo acelerado, también emparejadas,
la CPU media fue de 90 y 82 µs con la nueva y de 88 y 82 µs con la anterior, y
el máximo de unas 99 000 subtramas de cada una, 1012 y 1002 µs. En la subtrama del NPRACH la
mediana fue de 365 y 335 µs frente a 324 y 323 µs. La CPU de `[PERFIL]` no
distingue trabajo de pausas: en un intervalo marcó 3138 µs con el hilo dormido
3233 de 3372 µs. **No se ve una regresión, pero con cuatro pasadas no se
descarta una diferencia pequeña.** Queda repetirlo en Linux nativo.

## Cómo se mide

Sin radio, con la radio falsa (`tools/radio-falsa/captura.c`). No hace falta tocar el eNB.

| Archivo de la captura | Qué guarda | Se lee con |
|---|---|---|
| `tiempos.txt` | Por subtrama: tiempo ocupado, CPU del hilo y retraso frente al reloj de muestreo | `tools/tiempos.py` |
| `memoria.txt` | Memoria residente cada segundo de señal (fugas) | `tools/tiempos.py` |
| `perfil.txt` | Con `PERFIL=1`, en qué función está la CPU cada milisegundo | `tools/perfil.py` |

```
SIN_RITMO=1 PERFIL=1 tools/e1-oraculo-dl.sh nextgenbiot/compilacion:22.04 oraculo/dl/prueba-acceso 14 acceso
python3 tools/tiempos.py oraculo/dl/prueba-acceso
python3 tools/perfil.py  oraculo/dl/prueba-acceso
```

**La frecuencia de la CPU importa tanto como el código.** Al ritmo real, el hilo duerme entre subtramas. Con un gobernador de ahorro (`powersave`), la CPU baja de frecuencia y todo tarda unas 4 veces más. `SIN_RITMO=1` quita las esperas y mide a frecuencia alta, como el equipo de campo con `performance`. También acelera el oráculo unas 4 veces: se comprobó que la bajada sale idéntica bit a bit con y sin ritmo.

Las cifras son de un i5-7440HQ y **solo sirven para comparar versiones en la misma máquina**. Incluyen lo que tarda la radio falsa en calcular la huella de cada subtrama.

## Antes y después (modo `acceso`, µs por subtrama)

| | Versión | Media | p99 | p99,9 | Máximo | Subtramas > 1 ms |
|---|---|---:|---:|---:|---:|---:|
| **CPU a frecuencia alta** (`SIN_RITMO=1`) | Campo (`8bb4c94`, 16.04) | 134 | 287 | 1426 | 1758 | 77 de 24 524 |
| | **Actual (22.04)** | **74** | **133** | **236** | **480** | **0 de 54 579** |
| **Al ritmo real, con `powersave`** | Campo (`8bb4c94`, 16.04) | 569 | 1056 | 5857 | 6581 | 612 de 18 466 |
| | 22.04 sin estos cambios | 471 | 854 | 5254 | 5446 | 62 de 13 511 |
| | **Actual (22.04)** | **312** | **450** | **947** | **1077** | **3 de 13 758** |

Media, percentiles y máximo son tiempo de **CPU** del hilo; la última columna es tiempo de **reloj**. En otras pasadas de la versión actual a frecuencia alta hubo 1 subtrama de 54 754 y 2 de 195 001 por encima de 1 ms de reloj (hasta 6 ms) con menos de 0,5 ms de CPU: son expulsiones del planificador de un equipo de escritorio sin CPU aisladas. En campo, el eNB tiene CPU reservadas.

## Qué se cambió

| Función | Antes | Ahora | Por qué era lento |
|---|---:|---:|---|
| `process_nprach_NB_IoT` (cada 320 ms, haya preámbulo o no) | ~1300 µs | ~180 µs | Filtro de 257 coeficientes por cada una de las 1344 salidas, con tres módulos por término y sin vectorizar. El comentario decía «it is cheap» |
| `nb_ul_redemod` (cada subtrama con subida activa) | ~125 µs | ~22 µs | DFT directa de 12 tonos × 512 muestras × 14 símbolos, de un término en uno |
| `do_OFDM_mod_rt` y prefijo cíclico (cada subtrama) | — | — | Escala y copia muestra a muestra, con un puntero `volatile` |
| `output_handler` (cada subtrama) | — | — | 8 `malloc` por milisegundo que no se liberaban ([O9](correcciones.md)) |

**Los números de salida no cambian ni en un bit.** No se reordenó ninguna suma en coma flotante: se hacen las mismas operaciones en el mismo orden, en varias salidas a la vez (AVX2). `enb/tests/narrowcast/exactitud.py` compara las versiones nuevas con las que salieron al aire (`tests/narrowcast/referencia/`): 480 tramas de ruido, preámbulos y señal saturada por función, intermedios incluidos. Pasa con gcc 5.4, 11 y 15, y se ejecuta en cada construcción.

Esta comparación es necesaria porque el oráculo DL no ve la subida: la radio falsa solo entrega ruido de ±1 LSB.

## Qué no demuestra

- **No demuestra que esto cause o cure los `RX OVERFLOW` de campo.** A frecuencia alta, el detector antiguo se pasaba unos 0,5 ms cada 320 ms, y los búferes de red de 32 MiB absorben mucho más. Reduce la presión; la sospecha principal sigue siendo la tarjeta de red. Solo el campo lo dirá.
- **En un equipo sin el gobernador `performance`** el efecto sí era grave: más de 5 ms de bloqueo en cada ventana NPRACH, por encima de los 4 ms de adelanto del envío.

## Integración de la poda (20-12-2026)

Se recompiló `e1ae022` con la cadena local de 22.04, CMake limpio y ccache. La imagen `nextgenbiot/ejecucion:e7` reutiliza las capas de ejecución locales y sustituye el binario y el controlador. Queda por repetir la construcción completa de dependencias con el Dockerfile de E3a.

En la regresión en serie, los 27 263 bloques comunes en reposo y los 27 260 de acceso coincidieron con O8. También coincidieron los 27 260 de acceso por UHD y la bajada con dos cortes de 50,4 ms en el X300 simulado. Ambos receptores recuperaron los 170 bloques limpios. El RSS final fue de 1006 MiB en reposo y 1008 MiB en acceso. En acceso se midieron 66,4 µs de CPU media y 484 µs de CPU máxima, pero 2 de 62 876 subtramas superaron 1 ms de reloj, con un máximo de 15,33 ms. Falta medir con CPU aislada y radio física.

## Reserva de bloques de RLC y PDCP

Histórico: desde el 25-12-2026 ese asignador ya no existe ([RLC propio](rlc.md)).

En `integracion-e7` la reserva estática `mem_block_var` pasó de 299,6 a 18,8 MiB. Antes se inicializaban y bloqueaban en RAM las reservas para 16 móviles. Ahora cada tamaño empieza con una reserva y puede crecer hasta el mismo número de bloques de antes. Cada bloque adicional se reserva alineado a 64 bytes bajo el mutex existente y se recicla en la lista del mismo tamaño. Se libera al reiniciar o limpiar el asignador, por lo que el consumo depende del máximo uso simultáneo.

**Límite de la medida.** En reposo y en acceso con Msg3 inyectado, los contadores de este asignador dieron cero en todas las clases. El RSS bajó de 1006 a 725 MiB en reposo y de 1008 a 727 MiB en acceso. El primer crecimiento de cada clase implica reservar y poner a cero memoria. Si el sistema carece de RAM o alcanza su límite de memoria bloqueada puede fallar antes de alcanzar la capacidad nominal. Falta medir latencia y máximos con tráfico RLC/PDCP real. En reposo se observó una subtrama de 43,5 ms de reloj durante la construcción de la imagen de compilación. En acceso ninguna de 62 142 superó 1 ms.

Para medir ocupación se puede anteponer `NB_PERFIL_MEMORIA=1` a la orden de verificación. Al terminar normalmente, buscar `[MEM]` en cada `enb.log`. Cada línea indica tamaño en bytes, reserva inicial, máximo simultáneo y bloques adicionales reservados. Si el mutex está ocupado al salir se omite el informe.

La prueba `enb/tests/narrowcast/memoria.py` enlaza los objetos reales con una entrada de prueba. Verifica dos ciclos de inicialización y limpieza, 65 536 bloques de la clase de 64 bytes, el salto a 128 bytes, la reutilización FIFO y 33 bloques de 256 KiB. Se corrigió el límite de 256 KiB exactos, que antes seleccionaba descriptores de copia sin datos.

## Transporte LTE en el arranque de la PHY

El perfil de reservas del binario de `860f894` mostró 136 procesos HARQ de subida LTE y 280 de bajada LTE. El eNB NB-IoT utiliza sus propios canales. Se retiraron del arranque los constructores LTE `new_eNB_ulsch` y `new_eNB_dlsch`, incluidos los de SI, acceso y MCH. Se conservaron todos los contextos de subida NB-IoT. Además, cada entrada de `pusch_vars` reserva una estructura en lugar de un vector completo por entrada.

| Radio falsa sin ritmo | RSS anterior | RSS actual | CPU media | CPU máxima | Subtramas > 1 ms de reloj |
|---|---:|---:|---:|---:|---:|
| Reposo | 725 MiB | 324 MiB | 62,9 µs | 392 µs | 0 de 71 393 |
| Acceso | 727 MiB | 326 MiB | 67,8 µs | 451 µs | 1 de 67 170 |

El máximo de reloj en acceso fue de 2,635 ms. Estas cifras incluyen la radio simulada. La prueba de memoria enlaza los objetos del eNB y comprueba también que el reinicio de estadísticas y la baja por RNTI funcionan sin punteros de transporte LTE. El acceso simulado termina con el ACK inyectado de Msg4. Queda pendiente validar tráfico y desconexión con el módulo físico.

Con el binario recompilado sobre `nextgenbiot/compilacion:memoria` y empaquetado en `nextgenbiot/ejecucion:phy`, las cuatro comparaciones con O8 resultaron idénticas. UHD simulado se recuperó de dos huecos de 50,4 ms. El banco de subida, con el mismo binario montado en el contenedor de compilación, recuperó los 170 bloques limpios por receptor.

### Retirada de los códecs de transporte LTE (20-12-2026)

Se eliminaron las referencias por puntero al codificador DLSCH y al decodificador ULSCH de LTE y se retiraron ambos archivos del eNB. Con `size -A lte-softmodem`, la sección `.text` pasó de 2 404 226 bytes en `c0fcf9e` a 2 379 042 bytes (−25 184, un 1,05 %). La compilación limpia produjo 151 avisos.

La estimación del canal y la demodulación NPUSCH comparten dos tablas de solo lectura para los tonos de −6 a +5. La prueba `python3 enb/tests/narrowcast/exactitud.py` comprueba la huella de las 2 880 posiciones frente a `c0fcf9e`, incluidos los ocho ceros finales de cada fila.

Se compiló en tmpfs con `nextgenbiot/compilacion:memoria`. Por espacio en disco se montaron el ejecutable y, para X300, el controlador recién compilados sobre `nextgenbiot/ejecucion:phy`. La imagen almacenada sigue siendo la anterior.

| Radio simulada | RSS final | CPU media | CPU máxima | Subtramas > 1 ms de reloj | Bloques idénticos a O8 |
|---|---:|---:|---:|---:|---:|
| Reposo | 324 MiB | 65,4 µs | 363 µs | 0 de 69 064 | 27 263 de 27 263 |
| Acceso | 326 MiB | 68,5 µs | 454 µs | 1 de 66 909 | 27 260 de 27 260 |

En acceso, el máximo de reloj fue de 1,133 ms. Las cifras corresponden a una ejecución con radio simulada y sin tráfico de usuario.

La X300 simulada coincidió con O8 en los 27 260 bloques de acceso y los 8 249 bloques comparables con desbordes. Recuperó la recepción tras dos cortes de 50,4 ms cada uno. En el banco sintético de subida, ambos receptores recuperaron 170 de 170 bloques limpios.
