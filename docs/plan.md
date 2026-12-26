# Plan de trabajo

**Objetivo:** un eNB NB-IoT moderno, liviano y mantenible. Debe compilar en Ubuntu actual, ocupar poco, configurarse con un archivo en lugar de variables de entorno y poder integrarse en Lain5G. **Sin perder lo que ya funciona con el SIM7000G.**

**Regla principal:** el único comportamiento probado al aire es `8bb4c94` con los ajustes de `compose.fix21.yaml` ([referencia](referencia-campo.md)). Ningún cambio se acepta sin una comprobación sin radio que demuestre que el resultado es igual al de la referencia, o mejor y medido. Las pruebas al aire las hace el equipo en el laboratorio, con autorización vigente.

## Comprobaciones (oráculos)

| Oráculo | Qué compara | Qué necesita |
|---|---|---|
| **DL** | Banda base TX de cada subtrama (radio falsa, ajustes fix21): igual bit a bit que la de `8bb4c94`. Además se decodifica con `npdsch_ue` de srsRAN 4G | Binario de referencia (construirlo aquí o traer la imagen `campo-8bb4c94` de la PC del laboratorio) |
| **UL** | Las grabaciones IQ de subida del 16-12 se pasan fuera de línea por el decodificador nuevo, con los parámetros de cada concesión: deben decodificar los mismos Msg3 (o más) | Carpetas completas de las sesiones del 16-12 (`ul.iq`, `enb.log`, `captura.pcap`), de la PC del laboratorio |
| **Pila** | Registro por la radio falsa (`lab/oai-fakerf`) contra el MME CP1, `conformance/bench_cp.py` y `tests/narrowcast` | Laboratorio de Narrowcast-NB |
| **Campo** | Registro del SIM7000G (CEREG 1 + Attach complete) y UDP de 20 bytes | Sesión autorizada en la PC del laboratorio |

### Reglas de los oráculos

- **La referencia se graba dos veces** y las dos capturas deben ser idénticas antes de comparar ninguna versión nueva. Si no lo son, el oráculo no es determinista y no sirve.
- **Una captura trivial no vale.** `comparar_dl.py` rechaza (código 3) una referencia con menos de 20 huellas distintas o casi toda ceros: dos emisiones vacías son «idénticas» y no demuestran nada. **Comprobado:** sin MME, lte-softmodem no arranca la capa física y no emite ni una subtrama. El oráculo lleva un MME mínimo (`tools/mme-minimo/`) que solo contesta el S1 Setup, dentro del mismo contenedor y sin red.
- **El oráculo no necesita ir al ritmo real.** Con `SIN_RITMO=1` la radio falsa no espera al reloj: sale idéntico bit a bit y tarda la cuarta parte. Los tiempos sí dependen del ritmo y de la frecuencia de la CPU ([rendimiento](rendimiento.md)).
- **El oráculo DL no ve los cambios de subida.** Lo que se toque en NPRACH o NPUSCH sin cambiar el resultado se prueba función a función contra la versión de campo (`tests/narrowcast/exactitud.py`). Lo que sí cambie el resultado necesita las grabaciones del 16-12.
- **Dos modos DL.** `reposo` (sin UE) solo cubre NPSS, NSSS, MIB-NB y SIB. `acceso` inyecta un Msg1 y un Msg3 en el MAC real con los ganchos `OAI_NB_FAKE_*` del fork. Así cubre el RAR, la DCI del Msg3 y el Msg4, que es donde fix21 cambió el enlace descendente. Se exigen los dos.
- **Si E3 no da bit a bit** (otro compilador puede redondear distinto en coma flotante), se acepta solo con EVM ≤ −40 dB en la ventana de IQ **y** con `npdsch_ue` de srsRAN decodificando MIB, SIB1 y SIB2 de la captura nueva. Cualquier otra diferencia es un error hasta demostrar lo contrario.
- **El oráculo UL necesita las carpetas completas de las sesiones**, no solo `ul.iq`. El volcado guarda por subtrama una cabecera `{'NBUL', subtrama absoluta, Msg3 activo, RNTI}` y las muestras en el tiempo, pero no los parámetros de la concesión del Msg3 (MCS, unidades de recurso, repeticiones, subportadora). Esos salen de `enb.log`. Hace falta un arnés que llame al decodificador NPUSCH con esos parámetros: reproducir el IQ por el eNB entero no basta, porque el NPRACH que provocó la concesión no está en la ventana.
- **`usados.txt` es un mínimo, no la lista de lo que se conserva.** `depend.make` solo ve fuentes y cabeceras compiladas. Faltan las entradas de construcción: especificaciones ASN.1 de RRC y S1AP, `asn1tostruct.py` (donde está la corrección O1), `build_helper`, módulos de CMake y `tests/narrowcast`. **E2 se acepta solo si el árbol podado se construye desde cero y los dos oráculos DL siguen dando idéntico.**

## Etapas

| Etapa | Qué | Comprobación | Estado |
|---|---|---|---|
| **E0** | Importar `8bb4c94` y quitar documentación y datos que nada compila | Ningún archivo de construcción los referencia | **Hecho**: 140 → 62 MB, sin tocar código |
| **E1** | Construcción de referencia de `8bb4c94` sin cambios, exportando la lista de compilación (`compile_commands.json`) y las dependencias de cabeceras. Grabar el oráculo DL | Es la referencia | **Hecho** (20-12-2026): imagen `nextgenbiot/referencia:8bb4c94` (Ubuntu 16.04, gcc 5.4, UHD 3.15); pasan las pruebas del fork. El eNB compila 1172 de los 2831 archivos (`oraculo/referencia/resumen.md`). Oráculo DL determinista en reposo y en acceso (dos capturas idénticas en cada modo) |
| **E1b** | Pasar el oráculo DL a la imagen de campo `campo-8bb4c94` contra la referencia recompilada: confirma que la recompilación es lo mismo que salió al aire | DL bit a bit | **Descartado** (20-12-2026): no se puede traer nada de la PC del laboratorio |
| **E2** | Poda al eNB NB-IoT: un CMake nuevo y corto solo con `lte-softmodem` NB-IoT y el controlador USRP. Fuera oaisim, UE, simuladores, EXMIMO, bladeRF, LimeSDR, FlexRAN (y con él protobuf), MSC, RAL/MIH y X2AP | Objetos idénticos uno a uno (misma cadena 16.04) y DL bit a bit | **Hecho y verificado** (20-12-2026): `enb/CMakeLists.txt` sustituye al CMake de OAI (2270 líneas) y a `build_oai`; el árbol pasa de 2828 a 1196 archivos (63 → 33 MB). **2784 de 2785 objetos idénticos** a los del CMake viejo; el que falta es `lte-softmodem.c`, que solo cambia en la descripción XML de ITTI (ahora con las mismas macros que el código: aparece `RRC_CAUSE_DELAY_TOLERANT_ACCESS`). DL idéntico bit a bit en reposo y en acceso |
| **E3** | Ubuntu 22.04 (como Lain5G): compilador actual, CMake moderno, `asn1tostruct.py` en Python 3, la misma revisión de asn1c. Imagen Docker en dos etapas | DL bit a bit, pila, SIB1 idéntico | **E3a compila en 22.04** (gcc 11, `-fcommon`, asn1c `224dc1f`; `docker/e3a`) y pasan todas las pruebas del fork. El ASN.1 de RRC sale idéntico (3625 archivos) y el de S1AP con el mismo contenido. El oráculo DL encontró un **error real (O8, [correcciones](correcciones.md))**: el SIB1 se rellenaba con restos del montón. **Corregido y verificado**: 16.04+O8 solo difiere de la referencia en las subtramas del SIB1, y **22.04+O8 es idéntico bit a bit a 16.04+O8** en reposo y en acceso. **Imagen liviana hecha: 213 MB frente a 5,45 GB**, y el oráculo se pasa a la propia imagen final (`nextgenbiot/enb:22.04`), no solo a la de compilación. **E3b hecha** (20-12-2026): controlador USRP con UHD 4.10 en la imagen, idéntico bit a bit contra un X300 simulado ([radio](radio.md)). Falta un X300 real |
| **E4** | Configuración en lugar de variables: una estructura leída una vez del `.conf`, con los valores de fix21 por defecto. `FIX16` incondicional y fuera los experimentos ([tabla](referencia-campo.md#3-variables-experimentales-del-fork-y-qué-hacer-con-cada-una)) | DL bit a bit, UL, pila | **Hecho y verificado en DL** (20-12-2026): E4a, E4b y E4c dan idéntico bit a bit a la referencia en reposo (26 774 subtramas) y en acceso (26 756, con RAR y Msg4), y pasan las pruebas del fork y `tests/narrowcast/ajustes.py` ([configuración](configuracion.md)). **Sin medir:** la decodificación de subida y el supervisor con un UE (en E4c son doblado de constantes que en campo valían siempre lo mismo; hace falta el oráculo UL o el campo). El bloque muerto que saltaba el `goto nbiot_pdu_lista` ya se quitó (inalcanzable; código máquina equivalente) |
| **E5** | UHD 4.x (la misma versión que Lain5G). **Decidido (20-12-2026): la misma versión que Lain5G (4.10)**. Si el X300 ya trabaja con Lain5G, tiene la FPGA que hace falta; si no, hay que cargarla una vez | Campo | Desbloquea E3b |
| **E6a** | Tiempo real y memoria: medir el hilo de radio y quitar lo que lo bloquea, sin cambiar ni un bit de lo que calcula | DL bit a bit y, para la subida, `tests/narrowcast/exactitud.py` (mismas salidas que la versión de campo) | **Hecho** (20-12-2026): a frecuencia alta, la CPU por subtrama no pasa de 0,5 ms (antes, 1,4–1,8 ms en cada ventana NPRACH) y la media baja de 134 a 74 µs ([rendimiento](rendimiento.md)). Corregida una **fuga de 14 GB por hora** y varias lecturas sin inicializar ([O9–O11](correcciones.md)). **Falta el campo** |
| **E6b** | Receptor NPUSCH nuevo en C++20 y módem simulado para medirlo | Menos bloques perdidos que el heredado en todos los canales simulados | **Hecho** (20-12-2026): entre 4 y 12 dB mejor, combina retransmisiones ([subida](subida.md)). Opción `ul_receptor` para volver al anterior. **Falta el campo** |
| **E6c** | Que el eNB siga tras un RX OVERFLOW, causa del final de 8 de las 23 sesiones del 16-12 | X300 simulado con desbordamientos; bajada idéntica | **Hecho** (20-12-2026): hueco de 50 ms en la subida y la bajada no se corta ([radio](radio.md)). **Falta el campo** |
| **E6** | Mejoras de radio. Primero, muestreo a **1,92 MS/s** en standalone: 4 veces menos tráfico con el X300, contra la causa número 1 de fallos (RX OVERFLOW). Después, robustez del NPUSCH (con el oráculo UL), avance temporal y RNTI dinámico | UL, pila y **campo** | **1,92 MS/s hecho en simulación** (21-12-2026), con 7,68 por defecto ([detalle](muestreo-1920.md)). **Falta el campo.** Lo demás, pendiente |
| **E7** | Perfil `4g-nbiot-x310` para Lain5G con las imágenes del eNB y del fork de Open5GS (misma base v2.7.5 `7dfd9a3`) | Pila y campo | Pendiente |
| **E8** | Reescritura por capas en C++ moderno. **Es la prioridad desde el 22-12-2026** ([regla](#regla-de-trabajo-desde-el-22-12-2026)) | El oráculo de la capa: bajada bit a bit o batería del UE simulado, y los mismos bytes por radio y hacia el MME | **Bajada hecha** (20-12-2026): `nb/phy/dl`, idéntica bit a bit a OAI en todas las celdas salvo O15 ([abajo](#bajada-propia-nbphydl-hecha)). **Receptor NPUSCH hecho** (E6b). **RRC hecho** (22-12-2026): `nb/rrc` ([detalle](rrc.md)). **MAC hecho** (22-12-2026): `nb/mac`, con las mismas decisiones que el de OAI ([detalle y lo que sigue](mac.md)). **S1AP hecho** (22-12-2026): `nb/s1ap`; el eNB sobrevive a las caídas del MME ([detalle](s1ap.md)). **Lector de configuración hecho** (23-12-2026): `nb/config` ([detalle](configuracion.md)). **Capa de radio hecha** (23-12-2026): `nb/radio` ([detalle](capa-radio.md)). **Avisos a módems dormidos hechos** (24-12-2026), apagados por defecto ([detalle](paging.md)). Quedan de OAI la transformada, el receptor heredado (hasta el campo) y el controlador del USRP. **RLC hecho** (25-12-2026): `nb/rlc`; con él se van también el PDCP, el GTP-U y el UDP de OAI ([detalle](rlc.md)) |

## Regla de trabajo desde el 22-12-2026

Lo que hace avanzar el proyecto es sustituir capas de OAI por código propio, no arreglar código que se va a tirar.

- **En las capas que se van a reescribir** solo se corrige lo que tumbe el eNB o impida la prueba de campo. Lo demás se anota como requisito de la capa nueva.
- **No se poda por separado:** cada capa nueva borra la vieja.
- **Los errores se evitan en el código nuevo:** tipos estrictos, entradas comprobadas en un solo sitio, avisos del compilador como errores y pruebas desde el principio.
- **El avance se mide en lo que se nota en campo:** tiempo de conexión, kbit/s de subida y de bajada, módems a la vez y sesiones que terminan bien. Las líneas borradas no son un resultado.

## Lo que no promete este plan

- **No arregla por sí solo la estabilidad con el X300.** La principal sospecha sigue siendo la tarjeta de red. E6 reduce la carga, pero solo el campo lo confirma.
- **No hay garantía de cero errores.** Las pruebas sin radio no reproducen el canal ni el oscilador de un módulo real. Cada etapa con efecto en el aire necesita una sesión de campo.
- Las pruebas al aire siempre con autorización vigente y según las reglas de emisión de Narrowcast-NB (`docs/campo.md`, §1).

## Notas para E3

- **asn1c sin versión fija:** `build_helper` clona la rama por defecto de `gitlab.eurecom.fr/oai/asn1c`. El 19-12-2026 apuntaba a `224dc1f991b7e7ad705ce92e171b942f87b7b7e7` (`master` está en `4cc779f`). E3 debe fijar el commit que use la referencia.
- **Dependencias:** `build_oai -I` instala octave, texlive, doxygen, gtkwave y más, que el eNB no usa; de ahí buena parte de los 5 GB. E3 instala solo lo que enlaza el binario (`link.txt` de la referencia).
- **FlexRAN no entra:** solo se compila con `build_oai -a`, que no se usa. Por tanto, protobuf y protobuf-c tampoco hacen falta.
- **GCC ≥ 10 usa `-fno-common` por defecto:** el código viejo de OAI suele definir variables globales en cabeceras, y entonces fallará el enlace. La salida rápida es `-fcommon`; lo limpio es corregir las definiciones.
- **UHD:** la imagen de campo usa UHD 3.15 (FPGA del X300 para 3.15) y Lain5G usa 4.10. Es decisión del equipo (E5).

## Dónde quedó el trabajo (21-12-2026)

### Lazo cerrado con un UE simulado: hecho, empezar por aquí

`tools/ue-simulado.sh` recorre el acceso entero a través del eNB (NPRACH → RAR → Msg3 → Msg4 → NAS → liberación) a 7,68 y a 1,92 MS/s, sin radio ([UE simulado](ue-simulado.md)). Con él (y con AddressSanitizer) aparecieron y se corrigieron [O24–O44](correcciones.md): concesiones fuera de norma, mensajes largos que se perdían o mataban la conexión, la liberación que no llegaba al módem, el identificador S1AP viejo en la segunda conexión, el acceso de un módem ya conectado, la lectura SCTP de 1024 bytes, dos accesos a memoria fuera de sitio, una cabecera MAC de subida que un módem podía usar para escribir en la pila del eNB, PDU de RLC o mensajes largos con los que cualquier módem podía pararlo, y una segunda conexión con portador que lo tumbaba. En reposo no cambia nada de lo que se emite, y en la captura de acceso inyectado solo cambia el MCS de las concesiones que pasaban de 1000 bits (O24). En una sesión real cambia además lo que sale al aire al entregar datos, al liberar, con los NAS largos, cuando un módem conectado vuelve a acceder y al repetir un bloque de bajada sin confirmar (O26, O27, O29, O30, O33, O37 y O38).

**22-12-2026, segunda sesión: O41–O44.** Con O40 pasaron `tools/verificar-imagen.sh` y la batería entera bajo AddressSanitizer (48 de 48 a 25 y 6 PRB), que estaban pendientes. Al ampliar el UE simulado (identidad, causa y mensajes RRC que no tocan) y pasar datos al azar por los decodificadores RRC salieron [O41–O44](correcciones.md). El más grave: una causa reservada en el Msg3 apagaba el eNB.

- Con O41–O43, la batería ampliada (34 casos) pasa a 25 y 6 PRB, también bajo AddressSanitizer y sin informes. O44 se comprobó aparte con `tests/fuzz_asn1.py`.
- La imagen final, desde cero y con O44, pasa `DESDE_CERO=1 tools/candidata.sh`: bajada idéntica en reposo, acceso, X300 simulado y dos RX OVERFLOW, planificador en 1152 celdas y vuelta de la hipertrama.
- También pasan sobre ella `tools/verificar-imagen.sh` (con el banco de subida), siete casos clave del UE simulado a cada ritmo y 4 millones de mensajes de `tests/fuzz_asn1.py`.
- Cambia lo que recibe el MME: la causa de establecimiento y la identidad de cada conexión. Conviene mirarlo en el núcleo durante la sesión de campo.

En el equipo donde se compiló, `nextgenbiot/enb:22.04` y `nextgenbiot/compilacion:22.04` llevan hasta O44; las de O40 quedan con la etiqueta `antes-o41`. `nextgenbiot/asan:o41` lleva hasta O43.

Para seguir:

1. Sesión de campo con esta versión ([paso a paso](sesion-campo.md)), a 7,68 MS/s y después a 1,92: registro, datos en los dos sentidos, liberación y un segundo registro sin reiniciar el eNB. Probar también que el módem, conectado y tras más de 33 s sin tráfico, consiga mandar un dato: hará un NPRACH estando conectado (O37). Y, con mala señal, que la bajada perdida llegue al repetirse (O38). Si el MME usa portador (Initial Context Setup), el segundo registro comprueba además O40. Al soltar la conexión, mirar que al módem le llega la orden y la confirma (`confirmada por el modem` en el registro del eNB, O49). Lo de los avisos tiene [su propia lista](paging.md#para-probarlo-en-campo).
2. Lo que el UE simulado aún no hace: cobertura CE1/CE2 y repeticiones altas, desfase de frecuencia y canal con desvanecimiento y seguridad AS.
3. Todo lo que llega de fuera se prueba con datos al azar: cabeceras MAC (`nb/pruebas/mac.cpp`), RLC (`nb/pruebas/rlc.cpp`), mensajes RRC de subida (`tests/fuzz_asn1.py`) y S1AP (`tests/fuzz_s1ap.py`).
4. Lo que el eNB no hace y puede notarse en campo:
   - Paging: hecho el 24-12-2026, apagado por defecto ([avisos](paging.md)). Con el SIM7000G hace falta el fork de Open5GS con `mme.gtpu`.
   - Al Attach Request sin proteger se le quita la petición de información ESM, como hacía la versión de campo cambiando un byte a ciegas. Ahora se busca el elemento en el NAS ([S1AP](s1ap.md)). Decidir en campo si aún hace falta.
   - No pide repetir un Msg3 que llega mal: el módem repite el acceso entero.
   - El MAC no descuenta el SIB2/3 al colocar candidatos de DCI ([O21](correcciones.md)).
5. Memoria, sin urgencia:
   - En la captura de acceso inyectado la memoria residente sube unos 84 kB por segundo durante los primeros 18 s de turnos y después se queda plana aunque los turnos siguen [Medido]: es calentamiento, no una fuga por turno.

Lo del 20-12, a continuación.

### Información de sistema y transformada propias: hecho (25-12-2026)

El MIB, el SIB1 y el SIB2/3 los codifica `codec_si_nb.c` desde la configuración, y la transformada del modulador es `nb/radio/idft.hpp` ([detalle](capa-radio.md#información-de-sistema-y-transformada-25-12-2026)). Emiten lo mismo que las de OAI. No mejoran velocidad ni conexión. De paso salió que el SIB2 podía pedir repeticiones del ACK que el eNB no escucha ([O54](correcciones.md)).

**De OAI quedan** el controlador del USRP, que se reescribe con un X300 delante, y el receptor heredado con sus cabeceras, que se borra cuando el nuevo pase la prueba de campo.

### Control y registro propios: hecho (25-12-2026)

RRC, S1AP y el socket del MME van en un solo hilo (`nb/control`), y las líneas del registro las escribe `nb/registro` ([detalle](control.md)). Se quitaron las colas entre tareas de OAI (ITTI), su librería `liblfds`, el registro, el VCD y los mensajes de `openair2/COMMON`. No mejora velocidad ni conexión. De paso salió que `docker stop` no paraba el eNB ([O53](correcciones.md)).

### Un ping a un módem dormido llega y vuelve (25-12-2026)

El MME del fork de Open5GS ya entiende cómo contesta el SIM7000G a un aviso y lleva los datos por NAS en los dos sentidos (`mme.gtpu`, apagado por defecto; R11 a R13 en su `NBIOT.md`). Con el eNB entero y módems simulados, vuelven todos los pings mientras haya señal para entrar ([medidas](paging.md#medidas)).

- **De paso salió un fallo nuestro:** con doce módems despertando a la vez volvían dos pings de cada tres. Era el planificador ([O50](correcciones.md)).
- **Al eNB ya le sobraba su GTP-U,** que era de OAI: los datos no pasan por él. Se quitó el mismo día, junto con el [RLC y el PDCP](rlc.md).
- **Falta el campo:** el módem simulado es nuestra lectura de la norma.

### Avisos a módems dormidos: hecho (24-12-2026)

El eNB duerme a los módems sin tráfico (`inactividad`) y los avisa cuando los llama el MME (`paging`), todo apagado por defecto ([detalle y medidas](paging.md)). Se probó con el fork de Open5GS entero detrás y módems simulados con NAS de verdad, no con un MME de prueba: `tools/nucleo.sh` y `tools/ue-avisos.py`.

- **El aviso llega más lejos que el acceso de después.** Con la señal justa, lo que falla es volver a entrar.
- De paso salieron dos fallos nuestros con varios módems, ya corregidos: el eNB no aprovechaba las repeticiones de subida ([O48](correcciones.md); a −2 dB se pasa de contestar el 61 % de las llamadas al 100 %) y, con la celda llena, alguna orden de dormir no salía ([O49](correcciones.md)).

### Módem simulado con mala señal: hecho (23-12-2026)

`tools/ue-canal.py` mide cuántos accesos conectan según la señal, sin radio ([medidas](ue-simulado.md#medidas-23-12-2026)). Con los valores de campo el eNB necesita unos 2 dB, y lo limita el Msg3; con `msg3_mcs = 0`, unos −2 dB. Salieron dos fallos, [O46 y O47](correcciones.md), ya corregidos.

**O46 corregido (24-12-2026)**, con `turno_sin_ack`, apagado por defecto: a −3 dB y con `msg3_mcs = 0` conecta el 94 % en vez del 66, y dos módems ya no acaban con el mismo RNTI ([medidas](ue-simulado.md#el-turno-sin-ack-24-12-2026)).

### Bajada propia (`nb/phy/dl`): hecha

**Construcción desde cero hecha (20-12-2026)** con el árbol `30f1e06`, en otra PC (WSL 2, Ubuntu 22.04). Pasan todas las pruebas de `docker/e3a/Dockerfile`, el planificador en las 1152 celdas y la subida limpia. La bajada de la imagen liviana es idéntica a O8 en reposo (46 174 bloques), acceso (48 066) y X300 simulado (31 402). Las capturas O8 se regrabaron allí con el árbol `64c9ec7`, dos veces e iguales.

- **Pendiente de aclarar:** con RX OVERFLOW el eNB se recupera siempre y la bajada es idéntica, pero 2 de 4 pasadas tuvieron envíos tardíos (140 y 17). Sin desbordes, 0 en una pasada. Puede ser la virtualización [Inferencia]; por eso `verificar-imagen.sh` terminó con error y la subida se comprobó aparte.
- En esa PC hacen falta 45 s, no 14, para grabar la referencia de acceso.
- La corrección de O16 y O18 es posterior: se comprobó con una candidata incremental, no desde cero.

Es la primera pieza de OAI sustituida entera por código propio. Está escrita desde TS 36.211 y 36.212, en C++20 (`nb/phy/dl/bajada.hpp`, con interfaz en C en `nb_dl.h`), e incluye NPSS, NSSS, NRS, la CRS de LTE en el PRB ancla, NPBCH, la codificación y aleatorización de NPDCCH y NPDSCH, la colocación en QPSK y el giro por símbolo. La codificación convolucional con cola circular está en `nb/comun/convolucional.hpp`.

- **Separa el contenido de la rejilla.** Cada subtrama se arma en el PRB ancla (14 × 12) y `nb_dl_colocar` la gira y la copia en la rejilla LTE. Para pasar a 1,92 MS/s solo hay que cambiar esa colocación.
- **Idéntica bit a bit a la de OAI en todas las celdas [Medido].** `tests/narrowcast/bajada.py` comparó 309 260 casos con las funciones de OAI enlazadas: los 504 PCI, los seis anchos, todos los PRB ancla, los cuatro modos, 136 tramas de NPBCH por celda y bloques al azar. Solo difieren los 252 casos de la NSSS en los que OAI mandaba otra secuencia ([O15](correcciones.md)). Las huellas quedaron en `bajada_huellas.txt`. La prueba sigue valiendo sin OAI y se ejecuta en cada construcción.
- **En el eNB, idéntica al oráculo [Medido].** `tools/verificar-imagen.sh` dio coincidencia con O8 en todos los bloques comparables: 27 263 en reposo, 27 260 en acceso, 27 260 con el X300 simulado y 8572 con dos RX OVERFLOW, de los que se recuperó. Los dos receptores pasan la subida limpia. La CPU media por subtrama baja a 60 µs en reposo y 64 µs en acceso, con un máximo de 454 µs y ninguna por encima de 1 ms. La memoria en acceso pasa de 326 a 323 MB. El registro está en `oraculo/dl-bajada-propia.log`.
- Fuera de OAI: 13 archivos (3,4 MB, de ellos 3,3 MB de tablas de NSSS) y un búfer de 2 MiB que solo servía a la bajada heredada. Los archivos .c, .h y .cpp de `enb/` (sin pruebas) pasan de 667 a 654 [Medido].
- **También decide qué va en cada subtrama** (`nb/phy/dl/transmisor.hpp`, 20-12-2026): SIB1, SIB2/3, NPDCCH y los dos NPDSCH (RAR y datos), con sus repeticiones y aleatorizaciones. La frontera con OAI está en nFAPI: `handle_nfapi_dlsch_pdu_NB_IoT` y las funciones que empaquetan DCI convierten cada orden del MAC en una llamada a `nb_dl_*`, y `NB_IoT_TX_procedure` queda en una llamada por subtrama. La celda se configura al iniciar el PHY.
  - Comprobado con `tests/narrowcast/planificador.py`, que conduce el eNB por esas mismas funciones con órdenes al azar: en las 1152 celdas, la bajada de todas las subtramas y el espaciado que el RAR deja para el Msg3 coinciden con la máquina de estados de OAI, cuyas huellas se grabaron antes del cambio. Solo difiere el SIB1 de las celdas afectadas por [O17](correcciones.md), que estaba mal.
  - Corrige defectos de OAI que el oráculo no ve: O16 y O18 (R > 4), O20 (un RAR nuevo con otro a medias) y O21 (NPDCCH fuera del primer candidato). Tampoco se cae ya con un SIB2/3 o un MIB nulos.
  - En el eNB, `tools/verificar-imagen.sh` sigue dando idéntico a O8: 27 263 bloques en reposo, 27 260 en acceso, 27 260 con el X300 simulado y 8263 con dos RX OVERFLOW, de los que se recupera. La subida limpia pasa con el binario nuevo. CPU media por subtrama: 61 µs en reposo y 68 µs en acceso, máximo 392 µs; memoria, 321 y 323 MB. Registro en `oraculo/dl-maquina-estados.log`. Se compiló en memoria (`tools/candidata-memoria.sh` sobre `candidata:dl2`) porque no había disco.
- **La cadena de 16.04 ya no compila el árbol actual.** `enb/CMakeLists.txt` exige g++ ≥ 10. `docker/e2` y `docker/referencia` solo sirven para la referencia congelada de 8bb4c94.
- Solo una antena: el eNB se detiene con un mensaje si `nb_antennas_tx` o `nb_antenna_ports` valen más de 1.

Para seguir:

1. Sesión de campo: O16–O23 están corregidos y comprobados solo sin radio. Conviene probar la versión nueva con el SIM7000G más de 18 minutos y conectar un módem pasado ese tiempo (O23).
2. Probar en campo los 1,92 MS/s en standalone (E6), después de la sesión a 7,68. [Integrado y comprobado sin radio](muestreo-1920.md) sobre una construcción desde cero (21-12-2026); la señal de subida a través del eNB entero la prueba el UE simulado.
3. **Disco:** en la PC original quedaban unos 115 MB libres el 20-12, y `candidata.sh` pide 2,5 GB. En la PC con WSL hay sitio.
4. **Mientras no haya disco**, `tools/candidata-memoria.sh BASE SALIDA NOMBRE` compila con `/opt/oai` en memoria, ejecuta todas las pruebas y hace una imagen de ejecución de unos 10 MB. Como BASE sirve `nextgenbiot/candidata:dl2`, la última configurada con el `CMakeLists.txt` actual. La regresión se ejecuta desde una carpeta en `/tmp` con enlaces a `tools`, `tests`, `config`, `nb` y las capturas `o8-22-*` y `o24-acceso`. El banco de subida ejecuta el `lte-softmodem` de la imagen de herramientas: para probar el binario nuevo hace falta una con él (como `candidata:dl3h`).
5. Hecho con la [capa de radio propia](capa-radio.md): fuera la ruta de dos hilos y las estructuras de OAI.

### Retirada de OAI: en curso

El enlazador dice qué alcanza `lte-softmodem` (`-ffunction-sections`, `--gc-sections`) y `tools/poda/` borra lo demás.

| | Archivos .c/.h/.cpp de `enb/` (sin pruebas) | Líneas |
|---|---|---|
| `main` | 1170 | 1 093 459 |
| rama `e7-retirar-oai` | 669 | 202 696 |

- De esas líneas, 710 000 eran dos tablas del entrelazador turbo (`lte_interleaver.h`). Una se calcula ahora al arrancar con la fórmula de TS 36.212 (los 355 248 valores coinciden [Medido]); la inversa no la usaba nadie.
- Fuera: el modo teléfono (`UE_flag`), las tareas NAS y RRC del teléfono, el planificador MAC de LTE y casi todo `openair3/NAS`.
- `enb/exportados.txt` lista los símbolos que usan los módulos abiertos con dlopen. Si un módulo necesita otro, se añade ahí.
- En `integracion-e7` se unieron `1bfb872` y `9934afb`. Se retiró la inicialización de SIB, MBMS e instancias de UE LTE y se simplificaron las ramas de preprocesador. Esta poda es independiente del perfil de Lain5G llamado E7 en la tabla.
- La compilación limpia de `9934afb` dio una sección `.text` de 2 407 000 bytes frente a 3 112 264 en `f41084a`. Tras ajustar la reserva de bloques y retirar los búferes de transporte LTE, el acceso simulado consume 326 MiB. Falta medir los máximos con tráfico real ([rendimiento](rendimiento.md)).
- En ambas ramas se comprobó la bajada contra O8, la recuperación de dos desbordamientos y la subida sintética limpia con ambos receptores. El MME mínimo solo responde al S1 Setup. Quedan pendientes la pila completa y el equipo real.
- Se añadieron las notas de modificación a las cabeceras de los archivos podados.

Para seguir:

1. Repetir la regresión con `tools/verificar-imagen.sh` tras cada poda. Investigar el pico aislado de CPU de 305 ms visto en reposo en `f41084a`, que no se reprodujo en la segunda captura.
2. Repetir la poda hasta que no salga nada: `compila.sh` (en un contenedor con `nextgenbiot/poda:2`, el repositorio en `/n` y una carpeta temporal en `/s`), `podar_tabla.py`, `podar.py` y `cabeceras.py`. `podar.py --prueba --motivos` dice por qué se queda cada función. `compila.sh` y `unif.sh` llevan rutas de la sesión en la que se escribieron: ajustarlas.
3. Pasar asn1c y los paquetes de `docker/e3a/Dockerfile` a una imagen propia: hoy se descargan en cada construcción desde cero.
4. El RRC de LTE que queda (seguridad, reconfiguración) comparte funciones con CP-CIoT: sale con el RRC nuevo, no a trozos.

Después: MAC/RRC/S1AP nuevos (la bajada nueva y 1,92 MS/s ya están, arriba).

### Lo anterior

- Hecho y verificado sin radio: E0, E1, E2, E3 (imagen liviana con UHD 4.10), E4, E6a, E6b y E6c.
- Ciclo de trabajo: `tools/candidata.sh NOMBRE` (rápido) y `DESDE_CERO=1 tools/candidata.sh NOMBRE` antes de dar algo por bueno.
- **Qué puede seguir sin el laboratorio:** más escenarios en el UE simulado y bloques al azar contra RLC y ASN.1; continuar retirando código LTE y de UE sin uso. Ya se retiraron el codificador DLSCH y el decodificador ULSCH de LTE. El acceso simulado ocupa 326 MiB ([mediciones](rendimiento.md)).
- **Qué necesita el laboratorio:**
  - Una sesión de campo con la versión actual: valida O8 (el relleno del SIB1 cambia), el controlador con UHD 4.10, la subida nueva (`ul_receptor = "ambos"`) y E6c.
- **Del laboratorio no se puede traer nada** (20-12-2026): ni la imagen de campo ni las grabaciones del 16-12. El oráculo UL tiene que ser sintético: un generador de NPRACH y NPUSCH escrito desde la especificación, con canal simulado (ruido, desfase de frecuencia, retardo). Se da por bueno si lo decodifica el receptor actual, que ya descifró al SIM7000G real.
- **Siguiente:** la sesión de campo ([arriba](#lazo-cerrado-con-un-ue-simulado-hecho-empezar-por-aquí)): primero a 7,68 MS/s y después a 1,92.
- **La arquitectura sigue siendo la de OAI.** Medido con callgrind en un acceso completo simulado: se ejecutan 140 de los 460 archivos .c propios que se enlazan y cerca del 10 % del código máquina. De `openair3/NAS` (69 000 líneas) no se ejecuta ni una función. El acceso simulado no lleva tráfico NAS ni datos, así que parte de RLC, PDCP y S1AP sí hace falta aunque no aparezca.
- Corregidos los límites del planificador de acceso y el tratamiento de direcciones SCTP ([O13 y O14](correcciones.md)). Siguen pendientes cuatro avisos de alineación en el despacho de mensajes ITTI de SCTP.
- Revisión de tipos en `rrc_eNB.c` (revisados el 20-12-2026):
  - `rrc_eNB_send_S1AP_UE_CAPABILITIES_IND` recibía un mensaje NB-IoT y lo leía como LTE. Corregido ([O32](correcciones.md)): ahora solo se registra.
  - Corregido el cruce de tipos en Msg3. RRC recibe los bytes y la longitud de MAC directamente ([O12](correcciones.md)).
  - `rrc_eNB_send_S1AP_UPLINK_NAS` en `rrc_eNB_decode_dcch`: es la ruta LTE; NB-IoT usa `rrc_eNB_decode_dcch_NB_IoT`.
- Disco: hay que conservar `nextgenbiot/referencia:8bb4c94` (es el oráculo) y `nextgenbiot/compilacion:22.04` (base de las candidatas). Las demás candidatas se pueden borrar.
