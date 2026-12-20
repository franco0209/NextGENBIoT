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
- **Dos modos DL.** `reposo` (sin UE) solo cubre NPSS, NSSS, MIB-NB y SIB. `acceso` inyecta un Msg1 y un Msg3 en el MAC real con los ganchos `OAI_NB_FAKE_*` del fork. Así cubre el RAR, la DCI del Msg3 y el Msg4, que es donde fix21 cambió el enlace descendente. Se exigen los dos.
- **Si E3 no da bit a bit** (otro compilador puede redondear distinto en coma flotante), se acepta solo con EVM ≤ −40 dB en la ventana de IQ **y** con `npdsch_ue` de srsRAN decodificando MIB, SIB1 y SIB2 de la captura nueva. Cualquier otra diferencia es un error hasta demostrar lo contrario.
- **El oráculo UL necesita las carpetas completas de las sesiones**, no solo `ul.iq`. El volcado guarda por subtrama una cabecera `{'NBUL', subtrama absoluta, Msg3 activo, RNTI}` y las muestras en el tiempo, pero no los parámetros de la concesión del Msg3 (MCS, unidades de recurso, repeticiones, subportadora). Esos salen de `enb.log`. Hace falta un arnés que llame al decodificador NPUSCH con esos parámetros: reproducir el IQ por el eNB entero no basta, porque el NPRACH que provocó la concesión no está en la ventana.
- **`usados.txt` es un mínimo, no la lista de lo que se conserva.** `depend.make` solo ve fuentes y cabeceras compiladas. Faltan las entradas de construcción: especificaciones ASN.1 de RRC y S1AP, `asn1tostruct.py` (donde está la corrección O1), `build_helper`, módulos de CMake y `tests/narrowcast`. **E2 se acepta solo si el árbol podado se construye desde cero y los dos oráculos DL siguen dando idéntico.**

## Etapas

| Etapa | Qué | Comprobación | Estado |
|---|---|---|---|
| **E0** | Importar `8bb4c94` y quitar documentación y datos que nada compila | Ningún archivo de construcción los referencia | **Hecho**: 140 → 62 MB, sin tocar código |
| **E1** | Construcción de referencia de `8bb4c94` sin cambios, exportando la lista de compilación (`compile_commands.json`) y las dependencias de cabeceras. Grabar el oráculo DL | Es la referencia | **Hecho** (20-12-2026): imagen `nextgenbiot/referencia:8bb4c94` (Ubuntu 16.04, gcc 5.4, UHD 3.15); pasan las pruebas del fork. El eNB compila 1172 de los 2831 archivos (`oraculo/referencia/resumen.md`). Oráculo DL determinista en reposo y en acceso (dos capturas idénticas en cada modo) |
| **E1b** | Pasar el oráculo DL a la imagen de campo `campo-8bb4c94` contra la referencia recompilada: confirma que la recompilación es lo mismo que salió al aire | DL bit a bit | Pendiente: requiere la imagen de la PC del laboratorio |
| **E2** | Poda al eNB NB-IoT: un CMake nuevo y corto solo con `lte-softmodem` NB-IoT y el controlador USRP. Fuera oaisim, UE, simuladores, EXMIMO, bladeRF, LimeSDR, FlexRAN (y con él protobuf), MSC, RAL/MIH y X2AP | Objetos idénticos uno a uno (misma cadena 16.04) y DL bit a bit | **Hecho y verificado** (20-12-2026): `enb/CMakeLists.txt` sustituye al CMake de OAI (2270 líneas) y a `build_oai`; el árbol pasa de 2828 a 1196 archivos (63 → 33 MB). **2784 de 2785 objetos idénticos** a los del CMake viejo; el que falta es `lte-softmodem.c`, que solo cambia en la descripción XML de ITTI (ahora con las mismas macros que el código: aparece `RRC_CAUSE_DELAY_TOLERANT_ACCESS`). DL idéntico bit a bit en reposo y en acceso |
| **E3** | Ubuntu 22.04 (como Lain5G): compilador actual, CMake moderno, `asn1tostruct.py` en Python 3, la misma revisión de asn1c. Imagen Docker en dos etapas | DL bit a bit, pila, SIB1 idéntico | **E3a compila en 22.04** (gcc 11, `-fcommon`, asn1c `224dc1f`; `docker/e3a`) y pasan todas las pruebas del fork. El ASN.1 de RRC sale idéntico (3625 archivos) y el de S1AP con el mismo contenido. El oráculo DL encontró un **error real (O8, [correcciones](correcciones.md))**: el SIB1 se rellenaba con restos del montón. **Corregido y escrito; falta su oráculo**: compilar O8 en 16.04 (`docker/e2`) y en 22.04 (`docker/e3a`) y comprobar que 16.04+O8 solo difiere de la referencia en las subtramas del SIB1, y que 22.04+O8 es idéntico a 16.04+O8. Después, la imagen liviana (`--target ejecucion`) y medir su tamaño. **E3b** (controlador USRP con UHD) pendiente de la decisión de UHD (E5) |
| **E4** | Configuración en lugar de variables: una estructura leída una vez del `.conf`, con los valores de fix21 por defecto. `FIX16` incondicional y fuera los experimentos ([tabla](referencia-campo.md#3-variables-experimentales-del-fork-y-qué-hacer-con-cada-una)) | DL bit a bit, UL, pila | **Hecho y verificado en DL** (20-12-2026): E4a, E4b y E4c dan idéntico bit a bit a la referencia en reposo (26 774 subtramas) y en acceso (26 756, con RAR y Msg4), y pasan las pruebas del fork y `tests/narrowcast/ajustes.py` ([configuración](configuracion.md)). **Sin medir:** la decodificación de subida y el supervisor con un UE (en E4c son doblado de constantes que en campo valían siempre lo mismo; hace falta el oráculo UL o el campo). Queda el código que salta el `goto nbiot_pdu_lista` de la bajada |
| **E5** | UHD 4.x (la misma versión que Lain5G). **Decisión del equipo**: exige cargar otra imagen de FPGA en el X300 | Campo | Pendiente de decisión |
| **E6** | Mejoras de radio. Primero, muestreo a **1,92 MS/s** en standalone: 4 veces menos tráfico con el X300, contra la causa número 1 de fallos (RX OVERFLOW). Después, robustez del NPUSCH (con el oráculo UL), avance temporal y RNTI dinámico | UL, pila y **campo** | Pendiente |
| **E7** | Perfil `4g-nbiot-x310` para Lain5G con las imágenes del eNB y del fork de Open5GS (misma base v2.7.5 `7dfd9a3`) | Pila y campo | Pendiente |
| **E8** | Reescritura por módulos en C++ moderno, de uno en uno, solo donde exista un oráculo: generadores DL, lector de configuración, capa de radio | El oráculo del módulo | Pendiente |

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

## Dónde quedó el trabajo (20-12-2026)

- Hecho y verificado: E0, E1, E2 y E4 (ver la tabla).
- E3: O8 escrito (último commit), sin su oráculo. Para seguir: `docker build -f docker/e2/Dockerfile -t nextgenbiot/candidata:o8-16 .`, después `docker build -f docker/e3a/Dockerfile --target compilacion -t nextgenbiot/e3a:o8 .`, y `tools/e1-oraculo-dl.sh <imagen> oraculo/dl/<nombre>-<modo> 40 <reposo|acceso>` + `tools/comparar_dl.py`.
- Disco: unos 4 GB libres. Hay que conservar la imagen `nextgenbiot/referencia:8bb4c94` (es el oráculo); las candidatas se pueden borrar.
- Falta de la PC del laboratorio: la imagen `campo-8bb4c94` (E1b) y las carpetas de las sesiones del 16-12 (oráculo UL).
- Decisión pendiente del equipo: versión de UHD (E5), porque cambiar exige otra FPGA en el X300.
