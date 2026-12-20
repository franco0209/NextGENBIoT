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
- **Una captura trivial no vale.** `comparar_dl.py` rechaza (código 3) una referencia con menos de 20 huellas distintas o casi toda ceros: dos emisiones vacías son «idénticas» y no demuestran nada. Además hay que ver en `enb.log` que se programan MIB y SIB. Si sin MME el eNB no llega a emitir, el oráculo necesita un MME alcanzable (en campo, el S1 Setup tardó 3 s).
- **Dos modos DL.** `reposo` (sin UE) solo cubre NPSS, NSSS, MIB-NB y SIB. `acceso` inyecta un Msg1 y un Msg3 en el MAC real con los ganchos `OAI_NB_FAKE_*` del fork. Así cubre el RAR, la DCI del Msg3 y el Msg4, que es donde fix21 cambió el enlace descendente. Se exigen los dos.
- **Si E3 no da bit a bit** (otro compilador puede redondear distinto en coma flotante), se acepta solo con EVM ≤ −40 dB en la ventana de IQ **y** con `npdsch_ue` de srsRAN decodificando MIB, SIB1 y SIB2 de la captura nueva. Cualquier otra diferencia es un error hasta demostrar lo contrario.
- **El oráculo UL necesita las carpetas completas de las sesiones**, no solo `ul.iq`. El volcado guarda por subtrama una cabecera `{'NBUL', subtrama absoluta, Msg3 activo, RNTI}` y las muestras en el tiempo, pero no los parámetros de la concesión del Msg3 (MCS, unidades de recurso, repeticiones, subportadora). Esos salen de `enb.log`. Hace falta un arnés que llame al decodificador NPUSCH con esos parámetros: reproducir el IQ por el eNB entero no basta, porque el NPRACH que provocó la concesión no está en la ventana.
- **`usados.txt` es un mínimo, no la lista de lo que se conserva.** `depend.make` solo ve fuentes y cabeceras compiladas. Faltan las entradas de construcción: especificaciones ASN.1 de RRC y S1AP, `asn1tostruct.py` (donde está la corrección O1), `build_helper`, módulos de CMake y `tests/narrowcast`. **E2 se acepta solo si el árbol podado se construye desde cero y los dos oráculos DL siguen dando idéntico.**

## Etapas

| Etapa | Qué | Comprobación | Estado |
|---|---|---|---|
| **E0** | Importar `8bb4c94` y quitar documentación y datos que nada compila | Ningún archivo de construcción los referencia | **Hecho**: 140 → 62 MB, sin tocar código |
| **E1** | Construcción de referencia de `8bb4c94` sin cambios, exportando la lista de compilación (`compile_commands.json`) y las dependencias de cabeceras. Grabar el oráculo DL | Es la referencia | **Herramientas listas y probadas** (`tools/e1-referencia.sh`, `tools/e1-oraculo-dl.sh`, `tools/radio-falsa/captura.c`, `tools/comparar_dl.py`, `tools/lista_compilada.py`; `tests/test_herramientas.py`). Falta ejecutarlas: ~6–8 GB de disco y permiso para construir |
| **E2** | Poda al eNB NB-IoT: un CMake nuevo y corto solo con `lte-softmodem` NB-IoT y el controlador USRP. Fuera oaisim, UE, simuladores, EXMIMO, bladeRF, LimeSDR, FlexRAN (y con él protobuf), MSC, RAL/MIH y X2AP, según lo que E1 demuestre que no se compila | DL bit a bit, `tests/narrowcast` | Pendiente |
| **E3** | Ubuntu 22.04 (como Lain5G): compilador actual, CMake moderno, `asn1tostruct.py` en Python 3, la misma revisión de asn1c. Imagen Docker en dos etapas | DL bit a bit, pila, SIB1 idéntico | Pendiente |
| **E4** | Configuración en lugar de variables: una estructura leída una vez del `.conf`, con los valores de fix21 por defecto. `FIX16` incondicional y fuera los experimentos ([tabla](referencia-campo.md#3-variables-experimentales-del-fork-y-qué-hacer-con-cada-una)) | DL bit a bit, UL, pila | Pendiente |
| **E5** | UHD 4.x (la misma versión que Lain5G). **Decisión del equipo**: exige cargar otra imagen de FPGA en el X300 | Campo | Pendiente de decisión |
| **E6** | Mejoras de radio. Primero, muestreo a **1,92 MS/s** en standalone: 4 veces menos tráfico con el X300, contra la causa número 1 de fallos (RX OVERFLOW). Después, robustez del NPUSCH (con el oráculo UL), avance temporal y RNTI dinámico | UL, pila y **campo** | Pendiente |
| **E7** | Perfil `4g-nbiot-x310` para Lain5G con las imágenes del eNB y del fork de Open5GS (misma base v2.7.5 `7dfd9a3`) | Pila y campo | Pendiente |
| **E8** | Reescritura por módulos en C++ moderno, de uno en uno, solo donde exista un oráculo: generadores DL, lector de configuración, capa de radio | El oráculo del módulo | Pendiente |

## Lo que no promete este plan

- **No arregla por sí solo la estabilidad con el X300.** La principal sospecha sigue siendo la tarjeta de red. E6 reduce la carga, pero solo el campo lo confirma.
- **No hay garantía de cero errores.** Las pruebas sin radio no reproducen el canal ni el oscilador de un módulo real. Cada etapa con efecto en el aire necesita una sesión de campo.
- Las pruebas al aire siempre con autorización vigente y según las reglas de emisión de Narrowcast-NB (`docs/campo.md`, §1).
