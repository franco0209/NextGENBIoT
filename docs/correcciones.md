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
- `tests/narrowcast/run.py` (hoy en `sib1.c`): tras ensuciar el búfer y regenerar el SIB1, todo lo que va después del mensaje queda a cero.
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

Ese código ya no existe: lo sustituye el [S1AP propio](s1ap.md), que solo se conecta, no acepta conexiones. Queda pendiente una conexión S1 completa por IPv6.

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

## El lazo cerrado (O24 en adelante)

Hasta aquí las pruebas sin radio llegaban como mucho al Msg4 (ganchos `pruebas.msg1_falso`/`msg3_falso`). Con el UE simulado (`ue-simulado.md`) el acceso llega hasta el NAS y la liberación. Los errores siguientes salieron de ese recorrido y de revisar el código que atraviesa; cada uno dice cómo se comprobó. El UE es nuestra lectura de la norma: **falta verlos (o no) en campo.**

## O24 — Concesiones de subida que un Cat-NB1 no admite

**Estado: corregido (21-12-2026).** Base: [Medido] con el UE simulado; límite [Leído] en TS 36.213 16.5.1.2.

`schedule_UL_NB_IoT` usa la tabla de NPUSCH de Rel-14 (Cat-NB2). Si el módem anunciaba más de 125 bytes pendientes (informe de volumen del Msg3 o BSR), concedía bloques de más de 1000 bits, hasta 1384 (MCS 8, I_RU 7). Un Cat-NB1 no los admite: ignora la concesión y el eNB la repite hasta rendirse.

**Qué se cambió.** Cada concesión pide como mucho 125 bytes; lo que falte llega en el siguiente BSR.

**Comprobado.** El UE ya recibe concesiones válidas y un Msg5 de 300 bytes llega entero. En la captura de acceso solo cambia el MCS de 267 DCI N0 (de 8 a 6). No se sabe si en campo el módem llegó a anunciar tanto.

## O25 — Los mensajes de subida de más de 100 bytes se perdían

**Estado: corregido (21-12-2026).** Base: [Medido] con el UE simulado.

`rrc_eNB_decode_dcch_NB_IoT` decodificaba siempre 100 bytes, fuera cual fuera el tamaño del SDU, y seguía adelante si la decodificación quedaba a medias. Un Msg5 o un ULInformationTransfer con más de unos 90 bytes de NAS (datos CP-CIoT) no llegaba nunca al MME.

**Qué se cambió.** Se decodifica el tamaño del SDU; si no se decodifica entero, se descarta con un error.

## O26 — Un mensaje de bajada en dos bloques mataba la conexión

**Estado: corregido (21-12-2026).** Base: [Medido] con el UE simulado.

El RLC del eNB usaba para los SRB el `t-PollRetransmit` de 80 ms del `.conf` de campo, un valor de LTE. Con un NAS de bajada de más de unos 78 bytes, que va en dos bloques, el eNB retransmitía antes de que el UE pudiera mandar su estado; las retransmisiones ocupaban los turnos, el UE no tenía nunca subida y a la cuarta el RLC daba la conexión por perdida.

**Qué se cambió.** El eNB usa al menos 500 ms en los SRB (avisa si el `.conf` dice menos) y la plantilla queda en 500. Lo que se señala al UE no cambia. Esto basta mientras un bloque de bajada más su turno de subida quepan en 500 ms: con muchas repeticiones habrá que subirlo (NB-IoT llega a 180 s; el `.conf`, a 500 ms).

## O27 — Un estado RLC suelto no se mandaba nunca

**Estado: corregido (21-12-2026).** Base: [Medido] con el UE simulado.

El supervisor solo daba turno de bajada con más de 4 bytes pendientes. Un estado RLC (2 bytes) solo salía acompañando a datos: tras la última subida de un intercambio (un Attach Complete, un datagrama UDP) el módem repetiría su última PDU hasta el máximo de retransmisiones (8, según el RRCConnectionSetup-NB que le manda el eNB).

**Qué se cambió.** Un estado que lleva 64 subtramas esperando sin datos se manda solo.

**Comprobado.** El UE exige el estado de cada PDU con sondeo en menos de 2 s: con la imagen anterior falla, con esta pasa.

## O28 — El segundo acceso llegaba al MME con el identificador del primero

**Estado: corregido (21-12-2026).** Base: [Medido] con el UE y el MME de prueba.

El módem usa siempre el RNTI 0x0101, así que una conexión nueva reaprovecha el contexto RRC, y el `eNB-UE-S1AP-ID` solo se anotaba si estaba a cero: los Uplink NAS Transport de la segunda conexión llevaban el de la primera. Un MME real los rechazaría, y una orden de liberar la conexión vieja habría tirado la nueva.

**Qué se cambió.** Al llegar un RRCConnectionRequest nuevo se borran los identificadores S1AP de la conexión anterior. De paso, el MAC olvida el bloque de bajada que la anterior dejara a medias (si no, sería lo primero que recibiría el módem).

**Comprobado.** El MME de prueba compara el identificador de cada mensaje con el del Initial UE: falla con la imagen anterior, pasa con esta. (El segundo acceso que el MME rechazó en campo, sesión 121242, fue por la cabecera NAS; no hay indicio de que fuera esto.)

## O29 — La liberación no llegaba al módem

**Estado: corregido (21-12-2026).** Base: [Medido] con el UE simulado.

Ante un UE Context Release Command, el eNB generaba el RRCConnectionRelease de **LTE** y lo mandaba por SRB1, que el MAC de NB-IoT no transmite. El MME recibía el Release Complete, pero el módem no se enteraba y el eNB seguía dándole turnos.

**Qué se cambió.** RRCConnectionRelease-NB (causa *other*) por SRB1bis. El MAC lo entrega, espera a que el módem confirme el bloque, le deja una subida para el estado RLC y deja de darle turnos. Si pasan 2 s sin que confirme ningún bloque, los deja igualmente.

**Comprobado.** El UE lo recibe y contesta, el eNB anota la liberación confirmada y no concede nada después; también cuando el MME libera justo detrás de un NAS de bajada de 1400 bytes (`LIBERAR=2`). Ese caso destapó un fallo de la primera versión, que contaba los 2 s desde la petición: con el NAS por delante, cortaba antes de que el módem pudiera confirmar.

## O30 — Los NAS de bajada de más de 250 bytes salían recortados

**Estado: corregido (21-12-2026).** Base: [Leído]; la corrección, [Medido] con un NAS de 300 bytes.

`do_DLInformationTransfer_NB_IoT` devolvía el tamaño del mensaje en un `uint8_t`. Ahora devuelve el tamaño entero.

## O31 — Erratas en tablas de tamaños

**Estado: corregido (21-12-2026). No cambia lo que se emite hoy.** Base: [Leído] TS 36.213 16.4.1.5.1-1 y TS 36.321 6.1.3.1-1.

Las dos copias de la tabla TBS de bajada tenían `120.152` por `120,152` (una columna de menos en I_TBS 0) y 244 por 224 (I_TBS 5); la tabla de BSR, 5467 por 5476. Los datos usan siempre I_TBS 4 y las concesiones se recortan a 125 bytes, así que ninguna llegaba a usarse.

## O32 — La capacidad del UE de NB-IoT se leía como si fuera de LTE

**Estado: corregido (21-12-2026).** Base: [Leído] (lo señalaba el compilador).

Al recibir un UECapabilityInformation-NB, el eNB lo pasaba a las funciones de LTE (S1AP y RRCConnectionReconfiguration), que interpretan la estructura con la disposición de LTE: memoria ajena a partir de un mensaje que llega por radio. Solo se pide tras activar la seguridad, que en CP-CIoT no existe, pero un módem podía mandarlo sin pedirlo. **Ahora se anota y se descarta.**

## O33 — Todo mensaje del MME de más de 1024 bytes se perdía

**Estado: corregido (21-12-2026).** Base: [Medido] con un NAS de 1400 bytes en cada sentido.

El eNB leía el socket SCTP con un búfer de 1024 bytes, así que un mensaje S1AP mayor (datos de bajada de CP-CIoT, un NAS largo) llegaba partido en dos y ninguna mitad se podía decodificar. El módem no recibía nada y el MME no se enteraba.

**Qué se cambió.** El búfer es de 64 KiB, como en el MME. Además, un NAS de bajada de más de 1600 bytes (la SDU máxima de PDCP en NB-IoT) se descarta con un error: con más de 4096, PDCP paraba el eNB.

**Comprobado.** NAS de 1400 bytes de subida y de bajada, byte a byte, sin retransmisiones RLC.

## O34 — Un mensaje largo del MME desbordaba el búfer del texto XML

**Estado: corregido (21-12-2026).** Base: [Medido] con AddressSanitizer y un NAS de bajada de 4000 bytes.

El eNB vuelca cada mensaje S1AP a texto en un búfer de 10 000 bytes, y la función que genera `asn1tostruct.py` copiaba sin mirar el tamaño. Antes de O33 no se llegaba (no se leían más de 1024 bytes por mensaje); con O33, un NAS de unos 3 KB escribía fuera. Lo que no cabe se descarta: ese texto es solo para el registro.

## O35 — A 1,92 MS/s se leía fuera del búfer de subida en cada subtrama

**Estado: corregido (21-12-2026).** Base: [Medido] con AddressSanitizer en el recorrido del UE simulado.

La subida tenía fijo el PRB 22, el de la celda de 25 PRB. A 6 PRB la sonda de energía leía unos 400 bytes más allá de `rxdataF`, y el valor que registraba no era del PRB del ancla. La subida usa ahora el mismo PRB que la bajada (5 a 6 PRB, 22 a 25). El receptor propio, que es el que decodifica a 1,92, no usaba este índice.

## O36 — Un bloque de subida mal formado escribía en la pila del eNB

**Estado: corregido (21-12-2026).** Base: [Medido] con el analizador original y bloques aleatorios bajo AddressSanitizer (desborda la pila).

`parse_ulsch_header_NB_IoT` recorría las subcabeceras MAC sin límite: un bloque con más de cinco escribía fuera de tres arrays de la pila de `rx_sdu_NB_IoT`, y las longitudes podían dar la vuelta. El contenido llega por radio, así que cualquier módem, defectuoso o malintencionado, podía provocarlo. Ahora un bloque incoherente se ignora entero. De paso, el Msg3 ya no se decodifica con 100 bytes fijos (como en O25) y la identidad de contención se toma del principio del CCCH, también si la cabecera lleva relleno delante.

**Comprobado.** Tres millones de bloques aleatorios bajo AddressSanitizer y UBSan, sin una lectura ni escritura fuera. La recepción de RLC se revisó después, con el mismo método ([O39](#o39--una-pdu-de-rlc-mal-formada-o-un-mensaje-largo-paraban-el-enb)). **No revisado**: los decodificadores ASN.1.

## O37 — El acceso de un módem ya conectado no se completaba

**Estado: corregido (21-12-2026).** Base: [Medido] con el UE simulado (`REPOSO=1`); el procedimiento, [Leído] en TS 36.321 5.1.5 y TS 36.213 tabla 16.5.1-4. Falta verlo en campo.

En NB-IoT un módem conectado que tiene datos y no recibe turno solo puede pedirlo con un NPRACH, y el eNB deja de dar turnos tras 200 seguidos sin datos en ningún sentido (unos 33 s). El eNB trataba ese NPRACH como el de un módem nuevo: contestaba con el RAR, recibía el Msg3 con el C-RNTI y le daba la subida en el espacio dedicado, donde el módem no mira hasta resolver la contención. No veía ninguna concesión y abandonaba.

**Qué se cambió.** Con un Msg3 que lleva el C-RNTI del módem conectado, el eNB manda la concesión en el espacio común (Type-2, R = Rmax/8, solo el primer candidato, como el RAR), con el NDI alternado respecto a la última que le dio (para el módem es un bloque nuevo), y no le da turnos dedicados hasta que sale. Si había un bloque de bajada sin confirmar, se repite después ([O38](#o38--el-reenvío-de-un-bloque-de-bajada-alternaba-el-ndi)); un NACK durante un acceso espera igual.

**Lo que la norma no deja claro [Leído TS 36.321 5.4.2.1].** El NDI se compara con el de «la transmisión anterior», y la concesión del RAR no lleva NDI. El eNB supone que cuenta la última concesión al C-RNTI. Si un módem contara el Msg3 como NDI 0, el primer intento fallaría y el segundo acceso pasaría (el NDI alterna solo); también ocurre si el módem perdió las últimas concesiones.

**Comprobado.** `REPOSO=1`: con la imagen anterior fallan los tres accesos del UE, con esta llega el dato al MME. A 25 y 6 PRB pasan también `REPOSO=2` (acceso en plena bajada) y `NDI_RAR=1` (un acceso fallido y el siguiente completo).

## O38 — El reenvío de un bloque de bajada alternaba el NDI

**Estado: corregido (21-12-2026).** Base: [Medido] con el UE simulado (`REPOSO=2` y `sordodl`); la regla, [Leído] en TS 36.321 5.3.2.2. Falta verlo en campo.

Cuando un bloque de bajada no se confirmaba, el eNB repetía la misma PDU MAC alternando el NDI, como si fuera un bloque nuevo. Si el módem no había oído el primer envío (la DCI perdida por mala señal, o el módem ocupado en un acceso), para él ese NDI era el del último bloque que sí recibió: tomaba el reenvío por una repetición, contestaba ACK y lo tiraba, y el eNB lo daba por entregado. Venía así de fix21 (`HARQ_round` no se incrementa nunca). Un módem real puede recuperarlo después por RLC, más tarde y gastando reintentos [Inferencia]; el simulado no guarda PDU fuera de orden y se quedaba sin el mensaje.

**Cómo se encontró.** Con un NAS de bajada de 1400 bytes y un acceso en plena bajada (`REPOSO=2`), el mensaje no llegaba nunca completo.

**Qué se cambió.** El NDI solo se alterna con un bloque nuevo; un reenvío conserva el suyo. Si un acceso aleatorio llega con una bajada esperando su ACK, esa bajada también se repite como reenvío [Leído: esta ruta no se ha ejercitado].

**Comprobado.** `REPOSO=2` y el caso nuevo `sordodl` (el UE no oye un bloque) pasan a 25 y 6 PRB; con la imagen anterior `sordodl` falla porque el UE descarta el reenvío. `nackdl` exige ahora que el reenvío sea el mismo bloque con el mismo NDI. La subida ya lo hacía bien: el eNB solo alterna su NDI cuando el bloque anterior llegó.

## O39 — Una PDU de RLC mal formada o un mensaje largo paraban el eNB

**Estado: corregido (21-12-2026).** Base: [Medido] con el UE simulado (`rlcmalo`, `NAS_SUBIDA`, `ICS=1`) y `tests/fuzz_rlc.py`; el resto, [Leído].

La recepción de RLC AM se fiaba de lo que escribe el módem, y cualquiera que pasara el acceso aleatorio podía parar el eNB o hacerle leer y escribir donde no debía. No hace falta autenticarse.

| Qué llegaba | Antes |
|---|---|
| STATUS con un CPT reservado | `AssertFatal` («bytes following a control PDU»): el eNB se paraba [Medido] |
| STATUS con un tramo que acaba antes de empezar, de una PDU sin confirmar | `assert` y volcado de memoria [Medido] |
| Datos con un LI 0 | `AssertFatal` («SEND SDU REQUESTED 0 bytes») [Medido] |
| Mensaje de subida de más de unos 1860 bytes | desbordaba la pila, en un volcado hexadecimal para ITTI que no leía nadie [Medido: Msg5 con 3000 bytes de NAS] |
| Mensaje de más de 9000 bytes cuyo último segmento desborda | `AssertFatal` [Medido] |
| Datos con un LI mayor que la PDU | se aceptaban [Medido: el analizador original con PDU al azar] y al reensamblar se copiaba memoria de fuera del bloque [Leído] |
| Cabecera más larga que la PDU | copia de longitud negativa [Leído] |
| STATUS con un NACK de una SN no enviada | daba por confirmado todo y movía la ventana más allá de lo enviado [Leído] |

Con un NAS de 4000 bytes del MME en un Initial Context Setup pasaba lo mismo que con la subida larga [Medido].

**Qué se cambió.** Los dos analizadores comprueban cada longitud contra el tamaño de la PDU antes de leer, y la lista de NACK se comprueba entera antes de confirmar nada. Lo que no encaja se descarta con un aviso («PDU RLC descartada») sin mover ninguna ventana. Los cuatro volcados para ITTI se han quitado. Un mensaje de más de 9000 bytes se descarta sin parar el eNB. El NAS del Initial Context Setup tiene el mismo límite de 1600 bytes que el del Downlink NAS. Lo que manda un módem conforme se acepta igual que antes.

**Comprobado.** El UE simulado manda seis PDU mal formadas antes de su primer estado RLC y el intercambio NAS termina en la misma conexión; con la imagen anterior, tres de ellas paraban el eNB, cada una por su cuenta. `tests/fuzz_rlc.py`: 3 000 000 de PDU de datos y otras tantas de estado, en búferes de su tamaño exacto, bajo AddressSanitizer y UBSan, sin salirse; contra el analizador original falla enseguida.

**Desde el 25-12-2026** ese RLC ya no está. El [propio](rlc.md) no tiene ningún `assert` y pasa la misma prueba al azar en cada construcción (`nb/pruebas/rlc.cpp`, que sustituye a `tests/fuzz_rlc.py`).

## O40 — Con portador, la segunda conexión tumbaba el eNB

**Estado: corregido (22-12-2026).** Base: [Medido] con el UE simulado (`ICS=1,VECES=2`) y AddressSanitizer. Falta verlo en campo.

Cuando el MME manda el NAS en un Initial Context Setup (con portador), la primera conexión iba bien. En la segunda, el eNB contestaba al MME con dirección 0.0.0.0 y TEID 0, y al liberarla escribía fuera de una tabla de GTP-U y caía con violación de memoria. El contexto del módem se reaprovecha entre conexiones (RNTI fijo) y el contador de portadores ya creados no volvía a cero, así que el túnel nuevo se anotaba detrás del viejo y la liberación borraba el portador 0. Venía así de fix21.

**Cómo se encontró.** En la batería completa: `ICS=1` pasaba, `ICS=1,VECES=2` no, a 25 y 6 PRB.

**Qué se cambió.** Los contadores de portadores vuelven a cero al liberar y al empezar una conexión nueva (también si la anterior no recibió orden de liberar), y el borrado de túneles ignora un identificador fuera de la tabla.

**Comprobado.** Bajo AddressSanitizer, `ICS=1,VECES=3` e `ICS=1,VECES=2,LIBERAR=0` (reconexión sin liberar) pasan y todas las respuestas llevan la dirección y el TEID del túnel. Antes, `ICS=1,VECES=2` daba un desbordamiento de montón en `gtpv1u_delete_s1u_tunnel`.

## O41 — La causa de establecimiento llegaba mal al MME, y dos valores paraban el eNB

**Estado: corregido (22-12-2026).** Base: [Medido] con el UE simulado (`CAUSA=0..7`). Falta verlo en campo.

RRC copiaba la causa del Msg3 a S1AP sin convertirla, pero NB-IoT y S1AP las numeran distinto. Un registro normal (`mo-Signalling`) llegaba al MME como `highPriorityAccess`, los datos como `mt-Access` y `mt-Access` como `emergency`. Las causas 6 y 7 (reservadas) no existen en S1AP: un `AssertFatal` apagaba el eNB. Bastaba un Msg3 de cualquier módem, sin autenticar.

**Qué se cambió.** `nb_causa_s1ap` las traduce. `mo-ExceptionData` no existe en la gramática S1AP R10.5 y va como `mo-Data`, igual que los valores reservados.

## O42 — La segunda conexión llevaba la identidad de la primera

**Estado: corregido (22-12-2026).** Base: [Medido] con el UE simulado (`STMSI=1,VECES=3`; `STMSI=2,VECES=2,GUMMEI=1`). Falta verlo en campo.

El contexto RRC se reaprovecha entre conexiones (RNTI fijo) y en ese camino no se leían ni la identidad ni la causa del Msg3 nuevo. Un módem que se registra con identidad aleatoria y vuelve con su S-TMSI llegaba al MME sin S-TMSI; al revés, llegaba con el de la conexión anterior. Además, si el Msg5 traía el PLMN del MME registrado, solo se copiaba la primera cifra del MCC y del MNC: 999/70 salía como `000970` y no como `99f907`.

**Qué se cambió.** Cada Msg3 fija identidad, causa y estado de la conexión, y el PLMN del GUMMEI se copia entero.

## O43 — El eNB atendía mensajes RRC que no tocaban

**Estado: corregido (22-12-2026).** Base: [Medido] con el UE simulado (`rrcmalo`, `rrcantes`); lo del identificador 3, [Leído].

- Un segundo RRCConnectionSetupComplete-NB abría otra conexión en el MME con el mismo módem, y las dos se cruzaban.
- Un RRCConnectionReconfigurationComplete-NB que nadie pidió lanzaba una respuesta de Initial Context Setup y, con identificador 3, leía fuera de una tabla de 3.
- Un SecurityModeComplete hacía que el eNB mandara un mensaje de LTE por un canal que NB-IoT no usa.

**Qué se cambió.** `nb_dcch_esperado` descarta lo que no corresponde al estado de la conexión. Con CP-CIoT solo se aceptan el SetupComplete (una vez) y después los NAS de subida. Lo descartado se libera.

## O44 — Fuga en el decodificador ASN.1 con mensajes cortados

**Estado: corregido (22-12-2026).** Base: [Medido] con `tests/fuzz_asn1.py`.

El código que genera asn1c no liberaba el mapa de extensiones si el mensaje se cortaba en él: unos 800 bytes por mensaje. Se corrige con un parche del código generado de RRC (`fix_asn1`). Con él, 4 millones de mensajes al azar no dan accesos fuera de sitio ni fugas. El de S1AP, que solo recibe del MME, no se ha tocado.

## O45 — El SIB2 anunciaba valores distintos de los del `.conf`

**Estado: corregido (23-12-2026)** con el lector propio. Base: [Medido], comparando los dos lectores.

El lector de OAI convertía `bcch_modificationPeriodCoeff_NB` = 32, 64 y 128 en 16, y `npdcch_StartSF_CSS_RA` = 64 en 48 (con 48 no arrancaba). La configuración de campo usa 16 y 16, así que lo que salió al aire no estaba afectado.

## O46 — Si no se oye el ACK del Msg4, el eNB olvida al módem

**Estado: corregido en simulación (24-12-2026) y apagado por defecto.** Se enciende con `turno_sin_ack = true`. Sin probar con un módem real.

**Qué pasaba [Medido].** El módem recibe el Msg4, contesta el ACK, da el acceso por hecho y pasa a buscar en su propio espacio (USS). Si el ACK se pierde, el eNB repetía el Msg4 hasta cuatro veces en el espacio común, donde el módem ya no mira, y después lo borraba. Tenía dos consecuencias:

- **El módem se queda conectado y sin turnos.** Cuando vuelve con su C-RNTI, el eNB contesta «acceso de un RNTI que no esta conectado» y no sigue. Es lo que les pasó a los 529 accesos que se quedaron a medias en las medidas del 23-12.
- **Con varios módems, dos acaban con el mismo RNTI.** El eNB da por libre el número del que olvidó y se lo asigna a otro. Los dos contestan a las mismas órdenes, y lo que manda uno puede entrar en la conexión del otro. Con cuatro módems y desvanecimiento a 4 dB le pasó a 49 de 384 conexiones; a 1 dB sin desvanecimiento, a ninguna. De ahí salían los `ERROR retransmisión con otro tamaño` del UE simulado: los nueve casos que se miraron eran dos módems con el mismo RNTI.

**Qué se cambió** (`nb/mac/mac.hpp`). Sin ACK no se sabe si se perdió el Msg4 o la respuesta, así que se atienden los dos casos:

- El Msg4 se repite como antes, en las mismas subtramas.
- Además, el módem queda «en duda»: se le guarda el RNTI 15 s y se le dan hasta cuatro turnos de subida en su espacio, fuera del espacio común y sin tapar el Msg4. Si contesta, o si vuelve con su C-RNTI, está conectado.
- Cada turno son 344 bits en 80 ms: cabe el Msg5 habitual y aguanta poca señal.
- Con el ajuste encendido, una subida perdida se repite siempre con el mismo tamaño, como ya hacía `ul_adaptativa`.

**Comprobado** ([medidas](ue-simulado.md#el-turno-sin-ack-24-12-2026)). Los accesos perdidos por esta causa bajan de 10 a 0 de cada 96 a −2 dB, y de 13 a 0 con desvanecimiento a 4 dB. Con cuatro módems no se repite ningún RNTI en 383 conexiones. Quedan 4 accesos entre 2592 que no logran volver a entrar: el módem agotó diez preámbulos seguidos, casi siempre sin recibir el RAR. Tampoco hay fallos de memoria con el eNB entero bajo AddressSanitizer.

Pasan las 54 pruebas de la batería a 25 y 6 PRB, con el ajuste apagado y encendido. El caso nuevo `sinack` calla el primer ACK y exige completar sin otro preámbulo; apagado, falla. Con el ajuste apagado la bajada es idéntica bit a bit.

Que el módem no atienda el Msg4 repetido es nuestra lectura de la norma; falta verlo con uno real.

## O47 — El RLC de la conexión nueva se prepara después de mandar el Msg4

**Estado: corregido (25-12-2026)** con el [RLC propio](rlc.md): el RLC de la conexión se crea antes de mandar el Msg4, en el mismo hilo.

**Qué pasaba [Medido],** con 24 eNB a la vez y el tiempo a cuatro veces el real. En dos tandas de 1344 accesos se atascaron 70 y 36; en las demás, unos 6900 accesos, ninguno. El MAC mandaba el Msg4 por su cuenta y el RLC lo preparaba el hilo del RRC, sin que nadie lo esperara. Si ese hilo se retrasaba, el Msg5 lo atendía el RLC de la conexión anterior: lo tomaba por repetido, lo confirmaba y lo tiraba. El módem creía que había llegado, el MME no se enteraba y el eNB seguía dando turnos vacíos.

A velocidad real hacían falta unos 300 ms de retraso con los valores de campo, así que era raro.

## O48 — Con varios módems, repetir un bloque de subida no servía

**Estado: corregido en simulación (24-12-2026).** Siempre activo: no cambia nada de lo que se emite. Es un fallo nuestro (receptor de E6b y capa de radio), no de OAI: el receptor heredado no suma nunca.

**Cómo se encontró.** Midiendo los [avisos a módems dormidos](paging.md) con doce módems a la vez: a 0 dB, uno repitió el mismo mensaje más de quince veces sin que el eNB lo descifrara. Ahora, en la misma medida, ningún bloque necesita más de dos envíos.

**Qué pasaba [Medido].** Cuando un bloque llega con errores, el receptor guarda lo recibido y le suma el siguiente envío: así descifra señales que ningún envío suelto permite. Había sitio para un solo bloque en toda la celda, y para saber si un envío era repetido se miraba el último bloque de cualquiera. En cuanto otro módem hablaba en medio, o mandaba un ACK, lo acumulado se perdía. Con un solo módem no pasa, y todas las pruebas de repeticiones eran con uno.

**Qué se cambió** (`nb/phy/ul/npusch.hpp`, `nb/radio/escucha.hpp`). Cada módem tiene su propia suma y su propia cuenta de envíos: 64 sitios, uno por RNTI, 790 kB que se reservan al arrancar.

**Comprobado.**

- El receptor suelto, 328 bits a −3 dB con hasta cuatro envíos y otros dos módems en medio: antes llegaban 0 de 30 bloques; ahora, los 30 (`nb/pruebas/subida.cpp`, en cada construcción). `nb/pruebas/radio.cpp` comprueba la cuenta de envíos de cada módem.
- El eNB entero con cuatro módems, `msg3_mcs = 0` y `turno_sin_ack` (384 accesos por punto; tiempos a cuatro veces el real):

| | Antes, 0 dB | Ahora, 0 dB | Antes, −2 dB | Ahora, −2 dB |
|---|---|---|---|---|
| Bloques de subida perdidos | 70 % | 27 % | 77 % | 58 % |
| Accesos que se atascan y tienen que volver a entrar | 136 | 0 | 62 | 0 |
| Respuesta NAS, el 90 % en menos de | 11,1 s | 2,6 s | 12,1 s | 4,2 s |

- Doce módems dormidos a los que llama Open5GS, a tiempo real: a 0 dB se contesta el 100 % de las llamadas en vez del 36; a −2 dB, el 100 en vez del 61 (36 llamadas por punto).
- Con un solo módem nada cambia: 5090 bloques idénticos bit a bit. A 2 dB o más tampoco se nota.

## O49 — Con la celda llena, la orden de dormir podía no salir nunca

**Estado: corregido en simulación (24-12-2026).** Siempre activo, y cambia lo que sale al aire al soltar una conexión: la orden sale aunque tarde en tocarle turno, y a un módem que no la confirma se le insiste algo más. Falta el campo. Es un fallo nuestro (MAC de E8), no de OAI.

**Cómo se encontró.** Con doce módems que Open5GS duerme a la vez, entre una y cuatro órdenes por pasada no llegaban a emitirse.

**Qué pasaba [Medido].** El eNB da 2 s al módem para confirmar la orden de liberar, y los contaba desde que se la daba el MME, no desde que la emitía. Si había muchos esperando turno, el plazo se agotaba antes y la conexión se cerraba sin decírselo al módem. La red lo daba por dormido y él seguía creyéndose conectado: gasta batería y no oye los avisos.

**Qué se cambió** (`nb/mac/mac.hpp`). El plazo cuenta desde que la orden sale. Mientras espera turno o se está repitiendo, el límite son 30 s.

**Comprobado.** `nb/pruebas/mac.cpp` suelta a la vez hasta veinte módems que no oyen la orden hasta la tercera vez: todos la confirman, y sin el arreglo la prueba falla. Con el eNB entero y Open5GS, las últimas ocho medidas dieron 370 órdenes y salieron todas, menos cuatro que cortó el final de la medida.

## O50 — Con muchos módems despertando a la vez, un tercio de los pings no volvía

**Estado: corregido en simulación (25-12-2026).** Siempre activo. Cambia lo que sale al aire solo cuando hay cola: con la celda desocupada, la bajada es idéntica bit a bit. Falta el campo. Es un fallo nuestro (MAC de E8), no de OAI.

**Cómo se encontró.** Con un ping a la vez a doce módems dormidos y Open5GS detrás: con buena señal, los doce oían el aviso, entraban y el MME aceptaba su respuesta, pero solo volvían dos pings de cada tres, y en unos diez segundos.

**Qué pasaba [Medido].** El eNB se llenaba de repeticiones que no hacían falta:

- Mientras alguien entraba, los ya conectados no recibían turno para hablar, ni siquiera para confirmar lo que acababan de recibir.
- El RLC espera esa confirmación 500 ms y repite. Esas repeticiones pasaban delante del turno que el módem necesitaba para confirmar, y a la quinta se da por vencido.
- Los turnos «por si acaso» de los que no tenían nada que decir ocupaban la subida de los que sí.
- El módem que lleva 4 s esperando turno vuelve a entrar desde el principio: otro acceso más en la misma cola.

**Qué se cambió** (`nb/mac/mac.hpp`). El planificador apunta qué bloques piden confirmación. A quien debe una le toca hablar antes de recibir nada más, y los turnos «por si acaso» solo se dan cuando no espera nadie.

**Comprobado.**

- Doce módems dormidos, un ping a la vez a todos, tres rondas por señal, el eNB entero y Open5GS a tiempo real:

| Pings que vuelven (la mitad, en menos de) | −4 dB | −2 | 0 | 2 | 4 | 10 | 40 |
|---|---|---|---|---|---|---|---|
| Valores de campo, antes | | | 0 % | 92 % (10,8 s) | 83 % (12,3 s) | 64 % (9,4 s) | 69 % (11,3 s) |
| Valores de campo, ahora | | | 3 % | 92 % (5,0 s) | 100 % (5,8 s) | 100 % (5,1 s) | 100 % (5,6 s) |
| `msg3_mcs = 0` y `turno_sin_ack`, antes | 11 % | 75 % (13,7 s) | 61 % (11,4 s) | 58 % (9,4 s) | 56 % (8,2 s) | 69 % (9,0 s) | |
| `msg3_mcs = 0` y `turno_sin_ack`, ahora | 22 % | 100 % (10,0 s) | 100 % (6,7 s) | 100 % (6,1 s) | 100 % (5,8 s) | 100 % (5,7 s) | |

- Con 1, 2, 4, 8 y 20 módems a la vez y buena señal también vuelven todos ([tiempos](paging.md#medidas)).
- `nb/pruebas/mac.cpp`, en cada construcción: 1, 8 y 20 módems a la vez contestan todos, sin una sola repetición de más. Sin el arreglo la prueba falla. `./mac avalancha 100` da la tabla entera hasta 48 módems; a partir de unos 30 lo que limita es el acceso, no esto.
- La batería del módem simulado: 108 de 108 (54 casos, a 25 y 6 PRB). Con el eNB bajo AddressSanitizer, otras 54 a 6 PRB y 72 pings de Open5GS a doce módems, a 40 y a 0 dB: vuelven todos, sin un informe.

## O51 — Un mensaje GTP-U desconocido paraba el eNB

**Estado: corregido (25-12-2026):** el GTP-U de OAI ya no está y el puerto 2152 no se abre.

Al recibir por ese puerto un tipo de mensaje que no conocía, el programa se detenía en un `assert` en vez de ignorarlo (`NwGtpv1u.c`). Uno de ellos, End Marker, lo manda cualquier SGW al mover una sesión con portadores de radio. Con los datos por NAS ([avisos](paging.md)) el eNB no usa GTP-U para nada.

## O52 — El eNB podía caerse al arrancar

**Estado: corregido (25-12-2026).** La radio se enciende cuando el MME contesta al S1 Setup, y la celda la configuraba el hilo del RRC por su cuenta, sin que nadie comprobara que había terminado. Si se retrasaba, el hilo de radio usaba un planificador que aún no existía y el programa se caía con una violación de segmento.

**Cómo apareció [Medido].** Una caída entre los cientos de arranques del 25-12-2026, con el equipo cargado. El volcado señala `nb_mac_abrir`. La carrera ya estaba en las versiones anteriores, `476b135` incluida: retrasando 1 s la configuración del RRC se caen siempre. Reservar al arrancar la memoria de las conexiones ([RLC](rlc.md)) alargó un poco ese paso.

**Qué se cambió.** RRC, información de sistema y MAC se configuran desde `main`, antes de crear el hilo de radio, y ya no hay mensaje de por medio. Con el mismo retraso, el eNB arranca y el recorrido se completa.

## O53 — `docker stop` no paraba el eNB

**Estado: corregido (25-12-2026)** con el [control propio](control.md).

El programa ignoraba SIGTERM, que es lo que manda `docker stop`. A los 10 s Docker lo mataba, sin que el eNB llegara a decirle al equipo de radio que dejara de emitir [Medido: seguía en marcha a los 11 s]. Con Ctrl-C sí se cerraba bien. Ahora las dos señales hacen lo mismo y termina en medio segundo, también si aún no hay MME.

Solo afecta a quien arranca `lte-softmodem` como proceso principal del contenedor. Si lo lanza un guion, depende de que el guion pase la señal.

## O54 — El SIB2 podía pedir repeticiones del ACK que el eNB no escucha

**Estado: corregido (25-12-2026).** Con la configuración de campo no se notaba: pide una sola.

`npusch_ack_nack_numRepetitions_NB` le dice al módem cuántas veces repite el ACK del Msg4. El SIB2 anunciaba lo que dijera el `.conf`, pero el MAC reservaba el turno según otro dato, las repeticiones del preámbulo, y el receptor siempre escucha una. Con un 4, el módem seguiría transmitiendo mientras el eNB ya le está mandando lo siguiente [Deducido del código; no se probó al aire].

**Qué se cambió.** Con un valor distinto de 1 el eNB no arranca y dice por qué. Escuchar varias repeticiones ayudaría a los módems con mala señal, a los que hoy a veces no se les oye ese ACK ([O46](#o46--si-no-se-oye-el-ack-del-msg4-el-enb-olvida-al-módem)), pero hay que hacerlo entero: receptor, planificador y módem simulado.

En la misma revisión se corrigieron otros dos casos que la configuración de campo tampoco toca: con `npdcch_StartSF_CSS_RA = 1`, que en la norma vale 1,5, el planificador contaba 1; y se aceptaban anchos de banda que la radio rechazaba después.
