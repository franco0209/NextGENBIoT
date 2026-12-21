# Correcciones de nextGeNBIot

Continúan la numeración de las del fork de Narrowcast-NB (O1–O7, en `docs/fork-oai/` de ese repositorio). Cada una dice qué estaba mal, cómo se encontró, qué se cambió y cómo se comprobó.

## O8 — SIB1-NB: relleno a cero hasta el TBS (lectura fuera de búfer)

**Estado: corregido y verificado sin radio (20-12-2026). Cambia lo que se emite en las subtramas del SIB1 y falta validarlo en campo.**

**Cómo se encontró.** Al compilar en Ubuntu 22.04 (E3a), el oráculo DL dejó de dar idéntico frente a la referencia. Las diferencias estaban solo en la subtrama 4 de las tramas pares, en bloques de 8, es decir, en el SIB1-NB. Un volcado temporal de la codificación del SIB1 en las dos cadenas mostró que los bytes de entrada eran iguales hasta el 32 y distintos después.

**Qué estaba mal [Medido].**
- La celda anuncia un SIB1-NB con **TBS de 680 bits** (85 bytes; `schedulingInfoSIB1` 9–11 en TS 36.213, Tabla 16.4.1.5.2-1). La capa física lee TBS/8 = 85 bytes del búfer del SIB1.
- RRC reservaba ese búfer con `malloc16(32)` (`NBIOT_BCCH_BYTES`), sin ponerlo a cero. El mensaje ASN.1 ocupa 18 bytes.
- Los bytes 32 a 84 se leían de la memoria vecina del montón: encabezados de otros bloques de malloc (`0x55` en el byte 40 con gcc 5; `0x25` en el 72 con gcc 11). **El binario de campo transmitía ese relleno.** El SIM7000G lo toleró, porque el receptor deja de leer al terminar el mensaje ASN.1, pero es una lectura fuera de búfer y cambia con el compilador, la biblioteca C o la configuración.
- El búfer del SIB2/3-NB tenía el mismo defecto potencial (`malloc16(64)`, sin cero), aunque con la configuración actual no se notaba.

**Qué se cambió.** `NBIOT_BCCH_TB_BYTES = 85` (TBS máximo). Los búferes del SIB1-NB y del SIB2/3-NB tienen ese tamaño y se ponen a cero al reservarse; el del SIB1 también antes de cada regeneración (al cambiar los 8 bits altos del H-SFN). El del MIB-NB se pone a cero por higiene. Archivos: `enb/openair2/RRC/LITE/defs_NB_IoT.h` y `rrc_eNB.c`.

**Cómo se comprueba.**
- `tests/narrowcast/run.py`: tras ensuciar el búfer y regenerar el SIB1, todo lo que va después del mensaje queda a cero.
- **Oráculo DL [Medido]:**
  - 16.04 con O8 frente a la referencia: solo cambian subtramas del SIB1 (658 de 26 400 en reposo y 668 de 26 756 en acceso; ninguna fuera de la subtrama 4 de las tramas pares).
  - **22.04 con O8 frente a 16.04 con O8: idéntico bit a bit** en reposo (26 400) y en acceso (27 089).
  - Esa basura era la única diferencia entre los dos compiladores.

**Pendiente.** Una sesión de campo con O8: el SIB1 que recibe el módulo cambia (el relleno pasa de restos del montón a ceros).

## O9 — Fuga de memoria en cada subtrama (14 GB por hora)

**Estado: corregido y verificado sin radio (20-12-2026). No cambia lo que se emite.**

**Cómo se encontró.** El perfil del hilo de radio mostró `mprotect`, es decir, un montón que crecía en tiempo real. `output_handler()` (MAC) reservaba 8 bloques por subtrama para la respuesta a la PHY. La marca que debía liberarlos, `flag_malloc`, era una **variable local que valía 0 en cada llamada**, así que el `free` no se ejecutaba nunca.

**Cuánto [Medido].** 4016 kB por segundo de señal: unos 14 GB por hora, con la memoria bloqueada en RAM (`mlockall`). En las sesiones de 120 s de campo son unos 480 MB y pasó inadvertido. Un eNB encendido una hora agota la RAM.

**La trampa.** La fuga tapaba otro error. La PHY lee campos que el MAC no rellena (`start_symbol`, `n_srs`, `scrambling_sequence_initialization_cinit`…) y, como la memoria era siempre nueva, valían 0. Con un simple `free` habrían pasado a valer restos de otros bloques, como en O8.

**Qué se cambió.**
- MAC: la respuesta de cada subtrama usa búferes fijos que se ponen a cero (`respuesta`). Se liberan los nodos de bajada ya entregados. Los temporales de `schedule_UL_NB_IoT`, `schedule_DL_NB_IoT`, `USS_scheduling_module` y `rx_sdu_NB_IoT` viven en la pila.
- RRC: se liberan el contexto temporal del Msg4 (10 kB) y el Msg3 decodificado en cada intento de acceso.
- PHY: el contenido de la DCI, los 3 bytes empaquetados y el contexto NPDSCH del UE ya no se reservan en cada DCI.

**Comprobación [Medido].** Crecimiento de 0,0 kB/s en reposo y en acceso (`memoria.txt`, `tools/tiempos.py`). DL idéntico bit a bit en los dos modos.

## O10 — Lecturas de memoria sin inicializar y punteros recortados

**Estado: corregido y verificado sin radio (20-12-2026). No cambia lo que se emite con la configuración de campo.**

**Cómo se encontró.** Con valgrind (`memcheck`) sobre el eNB completo y la radio falsa, y con los avisos de gcc 11.

| Qué | Consecuencia |
|---|---|
| `Nid_cell` no se copiaba en la configuración del RRC NB-IoT | El MAC calculaba la trama de inicio del SIB1 y las secuencias base con un valor sin inicializar, y escribía en `sib1_flag[]` con ese índice. Con PCI 0 (campo) coincidía por casualidad; **con otro PCI, el SIB1 se planificaría mal** |
| `numRepetitionsPerPreambleAttempt` y `npdcch-NumRepetitionPaging` no se rellenaban | El SIB2 anunciaba lo que hubiera en la memoria. Salió 0 (n1 y r1) |
| Mensajes ITTI, instancia RRC, listas de UE del MAC, dirección SCTP | Restos de memoria en los campos que nadie rellenaba |
| RAR, Msg3 y Msg4: si la DCI no cabía, se seguía buscando hueco a partir de una subtrama sin valor | El resultado se descartaba, pero servía de índice en las tablas de subtramas: posible lectura fuera de rango |
| Texto del S1 Setup Response leído con `strlen` sin terminador | Lectura fuera del búfer |
| `rrc_ue_tree_NB_IoT_s_RB_NEXT` y `_RB_MINMAX` usadas sin declarar | El compilador las trataba como `int` y recortaba el puntero a 32 bits. Latente: hoy nadie llama a `rrc_rx_tx_NB_IoT` |

**Ojo con el `.conf`:** la plantilla de campo pide `numRepetitionsPerPreambleAttempt = 2`, pero ese valor **nunca llegó al SIB2**: al aire salió n1. Se fija n1 en el código, porque es lo probado y porque el detector solo usa la primera repetición. La clave del `.conf` se sigue ignorando.

**Comprobación [Medido].** valgrind sobre la versión final, con el acceso completo (Msg1, RAR, Msg3, Msg4 confirmado y concesiones de subida): 0 accesos inválidos y 0 lecturas sin inicializar, frente a más de 30 avisos antes. valgrind no ve todo: ni desbordes dentro de una misma estructura o de memoria estática, ni los caminos que este acceso no recorre.

**Para que no vuelva:** la construcción de 22.04 trata como errores las funciones sin declarar y los enteros usados como punteros.

## O11 — Listas de recursos de subida: escritura en puntero nulo y enlaces rotos

**Estado: corregido (20-12-2026). DL idéntico bit a bit; los casos que fallaban no se dan en el oráculo.** Base: [Leído].

- `maintain_available_resource`: si caducaba el **último** tramo de una lista, escribía en `NULL->prev` (SIGSEGV). El mismo código estaba repetido cinco veces; ahora es una función, `avanzar_recurso_UL`.
- `adjust_UL_resource_list`: al borrar el único tramo, también escribía en `NULL`. Al partir un tramo no actualizaba el `prev` del siguiente, que quedaba apuntando a un nodo que podía liberarse después.

## O12 — Longitud y ciclo de vida del Msg3 en RRC

El manejador de `RRC_MAC_CCCH_DATA_IND` copiaba los datos de MAC a un `SRB_INFO` de LTE y lo pasaba como `SRB_INFO_NB_IoT`. Aunque ambos tipos compartían el desplazamiento de recepción, el decodificador usaba siempre 100 bytes, ignoraba el estado devuelto por ASN.1 y conservaba la memoria del mensaje al salir.

RRC comprueba el tamaño frente al espacio disponible en el mensaje ITTI y entrega directamente la SDU y su longitud a `nb_decode_msg3`. Solo procesa solicitudes de conexión NB-IoT r13 completas. Libera las estructuras parciales o no admitidas y, tras procesar una solicitud, libera el árbol ASN.1 también en las salidas anticipadas. Si falla la reserva del contexto para una identidad S-TMSI, sale antes de acceder a sus campos.

La prueba `python3 /opt/oai/tests/narrowcast/memoria.py`, desde el directorio de compilación del eNB, enlaza el decodificador real. El ejemplo del simulador consume 72 bits tras retirar la cabecera MAC y PHR/DVI. Se comprueban el puntero nulo, las longitudes de 0 a 8 bytes y la solicitud completa de 9 bytes con identidad aleatoria `12 34 56 78 9a` y causa 1. Esa longitud corresponde al ejemplo. El código usa la longitud que MAC entrega en cada ocasión.

La prueba de acceso inyecta el Msg3 y el ACK de Msg4. Quedan pendientes el acceso por radio física, la reconexión con S-TMSI y la simulación de un fallo de reserva del contexto.

Con el binario recompilado y montado en el contenedor de ejecución, todos los bloques comparables coincidieron con O8. Se compararon 27 263 en reposo, 27 260 en acceso, 27 260 con X300 simulada y 8 493 con desbordes. La recepción se recuperó tras cortes de 50,3 y 50,2 ms. Cada receptor recuperó 170 de 170 bloques de subida limpia.

## O13 — Límites de los recursos de Msg3 y Msg4

En la retransmisión de Msg3, la búsqueda de un bloque para 11 bytes podía incrementar el índice 7 antes de consultar dos tablas de ocho columnas. Los MCS actuales encuentran espacio antes de ese límite. La búsqueda ahora recorre únicamente las columnas existentes y devuelve cero si ninguna sirve. El cálculo del retardo se comparte entre la comprobación de recursos y la DCI.

Para Msg4, la comparación estricta con el tamaño máximo dejaba el índice de subtramas sin asignar en caso de igualdad. El planificador ahora acepta el máximo exacto y descarta la asignación si el bloque no cabe en el búfer. La DCI usa directamente el índice de retardo seleccionado. El perfil actual construye un Msg4 de 18 bytes.

La prueba de memoria enlazada con el eNB comprueba los MCS 0 y 3, los cuatro retardos de retransmisión y tamaños de Msg4 de cero, 18 bytes, máximo y máximo más uno. El acceso inyectado cubre el camino normal. Sigue pendiente provocar una retransmisión de Msg3 con el módulo físico.

## O14 — Direcciones SCTP IPv4 e IPv6

La aceptación de conexiones reservaba un `struct sockaddr` y lo interpretaba como IPv6. La recepción de datos reservaba solo espacio para IPv4. Ambos caminos admiten ahora el tamaño de `sockaddr_storage`. Se valida la familia y la longitud antes de leer el puerto, conservando el orden de red para ITTI. Si falla la validación al aceptar, se cierra el nuevo descriptor. En recepción el puerto solo se usa para el registro.

La prueba de memoria comprueba las dos familias, direcciones truncadas, tamaño excesivo y familia desconocida. Para verificar el puerto contra `getsockname` con conexiones SCTP locales, ejecutar desde la raíz en Linux con SCTP e IPv6 habilitados.

```sh
gcc -Wall -Wextra -Werror enb/tests/narrowcast/sctp_loop.c -o /tmp/sctp_loop
timeout 10 /tmp/sctp_loop
```

Ambas familias pasaron dentro de un contenedor sin red externa. La prueba verifica la extracción del puerto en sockets reales. Queda pendiente una conexión S1 completa por IPv6.

La regresión conjunta O13/O14 con el binario montado en el contenedor dio coincidencia bit a bit con O8 en 27 263 bloques de reposo, 27 260 de acceso, 27 260 de X300 simulada y 8 523 con desbordes. La recepción se recuperó dos veces. Ambos receptores recuperaron los 170 bloques limpios. En acceso se midieron 326 MiB y ninguna de las 71 876 subtramas superó 1 ms de reloj.

## O15 — NSSS equivocada en uno de cada cuatro envíos con PCI 252–377

**Estado: corregido con la bajada nueva (20-12-2026). No afecta a la celda de campo (PCI 0) ni a lo que emite el oráculo.** Base: [Medido] con `tests/narrowcast/bajada.py`.

**Qué estaba mal.** `generate_sss_NB_IoT` elegía la tabla de la NSSS con un `switch` sobre q·4 + f, con q = ⌊PCI/126⌋ y f = (n_f/2) mod 4. El `case 11` (q = 2 y f = 3) no tenía `break` y caía en el 12. Con PCI 252–377, en las tramas con n_f mod 8 = 6 se mandaba la secuencia de q = 3 y f = 0. Un UE de esas celdas no encontraba la NSSS en uno de cada cuatro envíos: tardaba más en sincronizarse o veía otra celda.

**Cómo se encontró.** Al comparar la bajada nueva con la de OAI en todas las celdas. De 4032 casos de NSSS (504 PCI y 8 tramas), los únicos distintos son los 252 de q = 2 y f = 3, todos ellos.

**Qué se cambió.** La NSSS de `nb/phy/dl` se calcula con la fórmula de TS 36.211 10.2.7.2.1, con el producto de exponenciales de las tablas de OAI: los 266 112 valores de esas tablas salen iguales. La prueba admite esa diferencia y exige que aparezca en los 252 casos.

## O16 — NPDCCH con más de 4 repeticiones: aleatorización sobre lo ya aleatorizado

**Estado: corregido (20-12-2026), comprobado con una prueba escrita desde la norma y decodificado con srsRAN. Falta un módulo real. No cambia el acceso con la configuración de campo (R ≤ 4).** Base: [Medido] con `nb/pruebas/transmisor.cpp`.

TS 36.211 10.2.5.4 vuelve a iniciar la secuencia cada 4 subtramas del NPDCCH y la aplica a los bits codificados. OAI la aplica encima de los bits ya aleatorizados, en el mismo búfer. Desde la quinta repetición, el UE recibe e ⊕ c₁ ⊕ c₂ en vez de e ⊕ c₂, y si las dos subtramas coinciden, e sin aleatorizar. El oráculo no lo ve: el acceso simulado usa R ≤ 4.

El MAC siempre pide el hueco 0 del NPDCCH (`ncce_index = 0`, `output_handler_NB_IoT.c`). Por eso la máquina de estados nueva tiene un solo hueco: una DCI nueva sustituye a la que se esté repitiendo, como pasaba en OAI. El caso de dos DCI sumadas que describía antes esta sección no puede darse.

**Qué se cambió.** `transmisor.hpp` guarda aparte los bits codificados y los aleatoriza de nuevo cada 4 subtramas.

**Cómo se comprueba.** `nb/pruebas/transmisor.cpp` manda un NPDCCH con cada R de 1 a 2048 en tres celdas y compara todas las subtramas con las que pide la norma. Antes del cambio fallaban los 27 envíos con R > 4 (11 424 de 13 365 subtramas); ahora, ninguno. Los de R ≤ 4 ya pasaban.

**Receptor ajeno [Medido].** `tools/juez-srsran.sh` decodifica con srsRAN 4G cada copia por separado, con R de 1 a 128 y PCI 0, 251 y 503, en standalone:

| | Antes (`30f1e06`) | Ahora |
|---|---:|---:|
| NPDCCH: envíos que no se decodifican | 15 de 24 | 0 |
| NPDSCH: envíos que no se decodifican | 105 de 192 | 0 |

Como control, con la aleatorización de otra vuelta no se decodifica ninguno de 1164 bloques. El momento del reinicio lo fija el juez según TS 36.211 (10.2.3.1 y 10.2.5.2, leídos en V13.2.0 y V14.2.0): el receptor de UE de srsRAN promedia vueltas con aleatorizaciones distintas y no sirve con R > 4 [Leído].

**Pendiente.** Un módulo real con R > 4. Tampoco se han implementado las pausas de transmisión (`dl-Gap`), que solo existen si la celda las configura.

De paso: `dlsch_scrambling_Gen_NB_IoT` escribía hasta 32 bits más allá de `s_e` cuando el bloque ocupaba 10 subtramas de 320 bits (standalone). En la bajada nueva eso no ocurre.

## O17 — SIB1-NB sin codificar cuando su primera trama no es la 0 ni la 1

**Estado: corregido con la máquina de estados nueva (20-12-2026). No afecta a la celda de campo (PCI 0).** Base: [Medido] con `tests/narrowcast/planificador.py` y `nb/pruebas/transmisor.cpp`.

**Qué estaba mal.** TS 36.213 16.4.1.3 hace empezar cada repetición del SIB1-NB en la trama 0, 16, 32 o 48 según la PCI (4 repeticiones) o en la 0 o la 16 (8 repeticiones). `generate_SIB1` mandaba bien esas subtramas, pero solo codificaba el SIB1 si `trama % periodo` valía 0 o 1. Con 4 repeticiones y PCI mod 4 ≠ 0, o con 8 repeticiones y PCI impar, **nunca lo codificaba**: mandaba en su lugar el búfer de una codificación anterior, o ceros. Un UE de esas celdas no podía leer el SIB1 ni registrarse.

**Cómo se encontró.** Al leer la máquina de estados para pasarla a `nb/phy/dl`. Lo confirmó el banco: en esas celdas la huella del SIB1 de OAI es la misma con cualquier tamaño y contenido del SIB1.

**Qué se cambió.** El SIB1 se codifica en la primera trama de cada repetición (`transmisor.hpp`, `enviar_sib1`). Lo comprueba `nb/pruebas/transmisor.cpp`: en las 504 PCI, los 12 valores de schedulingInfoSIB1 y los dos modos, cada una de las 337 643 subtramas de SIB1 lleva su parte del bloque codificado en la primera trama de su repetición, y ninguna otra subtrama 4 lleva SIB1. Con la regla de OAI fallan 148 995.

## O18 — NPDSCH con R > 4 y más de una subtrama: se corta tras 4 subtramas

**Estado: corregido (20-12-2026), comprobado con una prueba escrita desde la norma y decodificado con srsRAN. Falta un módulo real. No cambia el acceso con la configuración de campo (R ≤ 4).** Base: [Medido] con `nb/pruebas/transmisor.cpp`.

Con R > 4, `generate_NDLSCH_NB_IoT` debía pasar a la siguiente subtrama del bloque tras cada 4 repeticiones y volver a empezar al terminar el bloque. Pero la rama que termina la transmisión cubre también el caso de que aún queden subtramas, así que con N_SF > 1 todo acaba tras las 4 primeras. El MAC tiene reservadas N_SF · R subtramas que se quedan vacías, y el UE no puede decodificar.

**Qué se cambió.** Tras cada 4 repeticiones se pasa a la siguiente subtrama del bloque. Al acabar el bloque se empieza otra vuelta, con aleatorización nueva, hasta sumar R.

**Cómo se comprueba.** La misma prueba de O16, con R de 1 a 2048, bloques de 1 a 10 subtramas y los dos NPDSCH. Antes fallaban los 153 envíos con R > 4 y más de una subtrama (289 740 subtramas); ahora, ninguno de los 264.

`planificador.py` ya no pide los casos de O16 y O18, que en OAI estaban mal. Sus huellas se volvieron a grabar con la máquina de estados de OAI (árbol `4da5b9e`), y el código corregido coincide en las 1152 celdas. El oráculo DL sigue idéntico bit a bit a O8: 123 720 bloques en reposo y 87 786 en acceso.

srsRAN también lo decodifica (tabla de O16).

**Pendiente.** Un módulo real con R > 4.

## O19 — DCI con R = 0: el NPDCCH se repite para siempre

**Estado: distinto en la bajada nueva (20-12-2026); el MAC no lo provoca.** Base: [Leído].

`DCIrep_to_real_rep` da R = 0 para combinaciones que no existen, por ejemplo DCIRep = 3 con Rmax = 4. En OAI el contador, sin signo, daba la vuelta y el NPDCCH se mandaba en cada subtrama libre hasta la siguiente DCI. La bajada nueva no manda una DCI con R = 0.

## O20 — Una DCI de RAR nueva estropea el RAR anterior o tumba el eNB

**Estado: corregido (20-12-2026).** Base: [Medido] sin radio, con `tests/narrowcast/planificador.py`.

`generate_eNB_dlsch_params_NB_IoT` escribía el RNTI de cada DCI de RAR en la única estructura del RAR. Si había otro RAR a medias, pasaba una de estas dos cosas:

- **El RAR anterior ya se estaba mandando.** Sus aleatorizaciones siguientes, una por vuelta de min(R, 4) repeticiones, usaban el RNTI nuevo, y el primer UE dejaba de poder decodificarlo.
- **El RAR anterior aún no había empezado.** Al llegar, su RNTI no coincidía con el de la última DCI y se trataba como datos de un UE. Si todavía no se había mandado ningún dato, se leía un puntero nulo y el eNB se caía.

**Con la configuración actual no puede pasar, [Leído].** El planificador solo usa el primer candidato, así que pone una DCI de RAR por periodo de búsqueda, que es de 256 subtramas (Rmax 16, G 16), y el RAR sale como mucho unas 140 después de su DCI. Además, con cobertura normal lleva R = 1 y no se vuelve a aleatorizar. Importaría con más candidatos, un periodo más corto o más repeticiones.

**Qué se cambió.** La capa física reconoce el RAR por su RNTI, que es un RA-RNTI (1 a 256; el MAC da los C-RNTI a partir de 0x101), y cada NPDSCH conserva el RNTI con el que se pidió. Unos datos sin DCI previa se ignoran con un error en el registro.

**Comprobado.** La prueba manda la DCI de otro UE en los dos momentos y compara la señal con la que sale sin ella. Antes, 27 subtramas distintas en el primer caso y caída del eNB en el segundo; ahora, 0 y 0. Las huellas del planificador se volvieron a grabar con la máquina de estados de OAI sin esas órdenes, y las 1152 celdas coinciden. `DESDE_CERO=1 tools/candidata.sh` ejecuta ahora el planificador.

**Otros dos defectos de la máquina de estados de OAI, corregidos de paso:** un SIB2/3 sin contenido que llegaba antes de su primera subtrama, o un MIB nulo en una trama múltiplo de 64, hacían que la capa física leyera un puntero nulo y el eNB se cayera. El propio código del MAC avisa de que puede mandar el SIB2/3 sin contenido. Ahora no se codifica lo que no hay.

## O21 — NPDCCH en un candidato que no es el primero: aleatorización con otra subtrama de inicio

**Estado: corregido (20-12-2026); hoy no se da en campo.** Base: [Leído] y [Medido] sin radio.

TS 36.211 10.2.5.2 inicia la aleatorización del NPDCCH al principio del espacio de búsqueda (k0) y después cada 4 subtramas de NPDCCH. OAI la inicia donde empieza la DCI. Coincide si la DCI ocupa el primer candidato o si empieza a un múltiplo de 4 subtramas de k0; si no, según la norma, el UE no puede leerla.

**A qué afecta.** A nada de lo que el eNB envía hoy:

- **Datos de cada UE.** `add_ue_NB_IoT` pone a todos los UE en el nivel 2, con R = 4 = Rmax: solo hay un candidato. La primera versión de esta nota decía que se usaba R = 1 y 4 candidatos, y era un error: el registro de la captura de acceso muestra DCIRep = 2 (R = 4).
- **Acceso.** RAR y Msg4 solo usan el primer candidato. La DCI que pide repetir el Msg3 prueba 8, pero no se llega a enviar: `wait_msg3_ack` se pone a 1 con el RAR y nada lo devuelve a 0 mientras se espera el Msg3.

La corrección hace falta para usar R < Rmax con los datos (menos subtramas por DCI con buena cobertura) o para activar la repetición del Msg3.

**Qué se cambió.** El MAC pasa a la capa física las subtramas que hay entre k0 y la DCI (`desde_k0`, en `schedule_result_t` y en las PDU de NPDCCH). `transmisor.hpp` numera las subtramas libres según pasan y reinicia la aleatorización cada 4 contadas desde k0, con el número de subtrama de ese momento.

**Comprobado.** `nb/pruebas/transmisor.cpp` envía 3360 DCI en todos los candidatos, con Rmax de 1 a 64, en banda y en standalone, y un SIB2/3 por medio en la mitad. Contando desde la propia DCI, como OAI, fallan 1020; con la corrección, ninguna. La prueba compara con un modelo escrito a partir de la misma lectura de la norma: que un UE espere exactamente esto sigue siendo [Leído], porque el juez de srsRAN solo prueba DCI que empiezan en k0. El oráculo sale idéntico (123 720 bloques en reposo y 87 786 en acceso).

Para comprobar el camino desde el MAC, que hoy no usa otros candidatos, se forzó en un árbol temporal R = 1 y el tercer candidato: las 569 DCI N0 (turnos de subida) salieron a 2 subtramas de NPDCCH del inicio del espacio de búsqueda, contado desde el k0 correcto, también con subtramas de sistema por medio.

**Pendiente antes de usar R < Rmax, [Leído].** El MAC coloca los candidatos con `is_dlsf`, que descuenta NPBCH, NPSS, NSSS y SIB1, pero no el SIB2/3. Con un SIB2/3 entre k0 y la DCI, la pondría donde el UE no la busca (TS 36.213 16.6).

## O22 — La DCI que pide repetir el Msg3 anuncia el doble de repeticiones de las que lleva

**Estado: corregido (20-12-2026); esa DCI no se llega a enviar hoy (ver O21).** Base: [Leído].

Llevaba DCIRep = 1, que con el Rmax de acceso de campo (16) significa R = 4, pero el MAC reservaba Rmax/8 = 2 subtramas y la capa física, que suponía Rmax = 4 en toda DCI N0, la mandaba con R = 2. El UE calcula desde el final de la DCI cuándo transmitir, así que habría enviado el Msg3 a destiempo. Ahora lleva DCIRep = 0 (R = Rmax/8), como el RAR y el Msg4, y el MAC indica a la capa física el Rmax de esa DCI. Con Rmax < 8 ya no se reservan 0 subtramas.

## O23 — A los 17,5 minutos de arrancar no puede entrar ningún módem, y a las 2 h 55 min se para el MAC

**Estado: corregido (20-12-2026), también la vuelta de la hipertrama.** Base: [Medido] con la radio falsa.

`schedule_RA_NB_IoT` recortaba la subtrama a 2^20 (1 048 576, 17,5 min), pero el contador del MAC cuenta 1024 hipertramas (10 485 760, unas 2 h 55 min). Pasados los 17,5 min buscaba sitio para el RAR, el Msg4 y la repetición del Msg3 en subtramas ya pasadas y no encontraba ninguno. Los UE ya conectados no lo notaban: su espacio de búsqueda usa el contador completo. Las capturas del oráculo no lo veían porque piden el acceso en la subtrama 15 000.

**Comprobado.** Antes de corregir, con un Msg1 falso a cada lado del límite: en la subtrama 1 048 063 el acceso se completa hasta el ACK del Msg4; en la 1 048 575 no sale el RAR. Con la corrección, ese mismo acceso se completa. El oráculo sigue idéntico.

### La vuelta de la hipertrama, a las 2 h 55 min

**Qué estaba mal.** Al volver el H-SFN de 1023 a 0, el tiempo del MAC pasa de 10 485 763 a 4, pero las listas de recursos y los turnos pendientes se quedaban con los valores de antes. `maintain_available_resource` tenía código para bajarlos, que no se ejecutaba nunca: esperaba que la subtrama valiera 0, cuando el MAC salta de 10 485 763 a 4, y restaba 40 960 en vez de 10 485 760. Desde ese momento ningún módem podía entrar y los conectados dejaban de recibir turnos.

**Qué se cambió.** El MAC compara siempre en una escala continua: `convert_system_number` y `schedule_RA_NB_IoT` ya no recortan. Al detectar la vuelta, `nb_mac_ahora` baja a la vez todo lo que se guarda en subtramas absolutas (`nb_mac_desplazar` y los tiempos del supervisor). `MAX_SUBFRAME` vale lo que dura la cuenta.

**Comprobado, [Medido] sin radio.** `tools/vuelta-hipertrama.sh` arranca el eNB en el H-SFN 1021 (ajuste de prueba `hsfn_inicial`), cruza la vuelta y compara todo lo emitido con otro que arranca en 509 y no la cruza. En unas 130 000 subtramas después de la vuelta solo cambia el SIB1, que lleva los bits altos del H-SFN. También coinciden la trama y la subtrama en las que el eNB escucha cada NPUSCH; la radio falsa no trae señal de subida, así que la recepción en sí no se prueba ahí.

| | Turnos de subida al UE conectado | Acceso que empieza en la vuelta | Subtramas distintas, sin contar el SIB1 |
|---|---|---|---|
| Sin bajar los contadores | se cortan (97 en total) | no sale el RAR | más de 9500 en cada caso |
| Corregido | siguen (921) | se completa | 0 y 0 |

Los datos de bajada no salen en esta captura. Forzándolos en un árbol temporal (1719 envíos), también coinciden. Ninguno cruza la vuelta, porque el planificador no pone un envío y su ACK a los dos lados de una ventana NPRACH y la vuelta coincide con una si el periodo NPRACH es el de campo (320 ms) o cualquier otro menos 240 ms.
