# nextGeNBIot

eNB NB-IoT para una red privada con Open5GS, pensado para mantenerse: Ubuntu actual, imagen liviana, configuración en un solo archivo y código limpio.

**No parte de cero.** Parte del eNB que ya registró un módulo real: el fork de OpenAirInterface de Narrowcast-NB en el commit `8bb4c94`. Con él, el 16-12-2026, el SIM7000G se registró por radio física seis veces y entregó un datagrama UDP por CP-CIoT. La base es la rama `develop-nb-iot` de OAI, con O1–O7 y fix21 encima. Origen y licencia: [ORIGEN.md](ORIGEN.md).

## Por qué un proyecto nuevo

| Problema de la base actual | Qué hace nextGeNBIot |
|---|---|
| Solo compila en Ubuntu 16.04 | Pasar a Ubuntu 22.04, la misma base que Lain5G (E3) |
| Imagen de ~5,3 GB con todo el entorno de compilación | Imagen en dos etapas, 244 MB con UHD: solo los binarios y sus bibliotecas (E3) |
| Pierde 4 MB de memoria por segundo: 14 GB en una hora encendido | Corregido (O9) |
| El detector NPRACH bloquea el hilo de radio más de 1 ms en cada ventana | 7 veces más rápido, con los mismos resultados bit a bit (E6a) |
| ~25 variables `OAI_NB_*` que activan arreglos, algunas leídas en rutas de tiempo real | Una configuración leída una vez, con los valores probados por defecto (E4) |
| Árbol de OAI completo: simuladores, UE, otras tarjetas, documentos | Solo el eNB NB-IoT y el controlador USRP (E0 y E2) |
| 8 de 23 sesiones del 16-12 cayeron por RX OVERFLOW con el X300 | Muestrear a 1,92 MS/s en standalone, 4 veces menos tráfico (E6, con validación en campo) |

## Estado

| Etapa | Estado |
|---|---|
| E0: importar `8bb4c94` y quitar documentación y datos sin uso | **Hecho**: 140 → 63 MB, sin cambiar código (y 33 MB tras E2) |
| E1: construcción de referencia y oráculo DL | **Hecho**: referencia de `8bb4c94` y oráculo DL determinista (reposo y acceso) |
| E4: ajustes en el `.conf` en lugar de ~25 variables `OAI_NB_*`; arreglos de campo siempre activos; fuera experimentos y ramas muertas | **Hecho**: idéntico bit a bit a la referencia en bajada ([configuración](docs/configuracion.md)). La subida falta medirla con el oráculo UL o en campo |
| E3a: Ubuntu 22.04 | **Hecho**: compila en 22.04 y emite idéntico bit a bit que en 16.04. Por el camino se corrigió un error real del SIB1 ([O8](docs/correcciones.md)), pendiente de validar en campo. **Imagen liviana de 244 MB** con el controlador USRP y **UHD 4.10**, verificada con el oráculo y contra un X300 simulado ([radio](docs/radio.md)). Falta un X300 real |
| E6a: tiempo real y memoria | **Hecho sin radio**: la CPU por subtrama no pasa de 0,5 ms a frecuencia alta (antes, 1,8 ms; [rendimiento](docs/rendimiento.md)). Memoria estable y, en valgrind, ninguna lectura sin inicializar ([O9–O11](docs/correcciones.md)). Falta el campo |
| E2: solo el eNB NB-IoT, con un CMake nuevo | **Hecho**: de 2828 a 1196 archivos; 2784 de 2785 objetos idénticos a la compilación de OAI y DL bit a bit |
| E6b: subida nueva en C++20 | **Hecho sin radio**: entre 4 y 12 dB menos de señal que el receptor de campo, y combina retransmisiones ([subida](docs/subida.md)). Falta el campo |
| E6c: seguir tras un RX OVERFLOW | **Hecho sin radio**: antes apagaba el eNB (8 de 23 sesiones); ahora son 50 ms sin subida ([radio](docs/radio.md)). Falta el campo |
| Retirada de OAI | Integrada en `integracion-e7`. El arranque prescinde de SIB, MBMS y búferes de transporte de LTE. En acceso simulado el RSS bajó de 1008 a 326 MiB ([mediciones](docs/rendimiento.md)). MAC, RLC, RRC, S1AP, RLC, el control, la lectura del `.conf`, la información de sistema y la capa de radio ya son propios; quedan el controlador del USRP y el receptor heredado (hasta el campo). |
| E8: bajada propia | **Hecho sin radio**, también desde cero: `nb/phy/dl` sustituye a la bajada de OAI (NPSS, NSSS, NRS, NPBCH, NPDCCH, NPDSCH y giro) y a su máquina de estados: decide qué va en cada subtrama según las órdenes del MAC. Idéntica bit a bit a OAI en todas las celdas posibles, salvo cuatro errores de OAI que ya no están: la NSSS de algunas PCI, el SIB1 sin codificar y los envíos con más de 4 repeticiones ([O15 a O18](docs/correcciones.md)), y al oráculo en reposo, acceso, X300 simulado y desbordes. Fuera 3,4 MB de OAI |
| E8: S1AP propio | **Hecho sin radio**: si el MME se cae, se reinicia o arranca tarde, el eNB vuelve a dar servicio solo, 1 s después; antes había que reiniciarlo, y un Reset o un Error Indication lo tumbaban ([S1AP](docs/s1ap.md)). Falta el campo |
| E8: configuración propia | **Hecho sin radio**: un `.conf` equivocado detiene el arranque y dice en una línea qué clave corregir; antes algunos errores pasaban sin aviso y otros daban una aserción. Con la configuración de campo el eNB hace lo mismo que antes ([configuración](docs/configuracion.md)) |
| E8: capa de radio propia | **Hecho sin radio**: emite lo mismo que antes, bit a bit, a 25 y a 6 PRB. No mejora velocidad ni conexión ([capa de radio](docs/capa-radio.md)). Falta el campo |
| E8: avisos a módems dormidos (paging) | **Hecho sin radio**, apagado por defecto: el eNB duerme a los módems sin tráfico y los avisa cuando los llama el MME; antes, a un módem dormido no se le podía mandar nada. Probado con el fork de Open5GS de verdad: el ping a un módem dormido llega y vuelve. Con el SIM7000G hace falta ese fork con `mme.gtpu` ([avisos](docs/paging.md)). Falta el campo |
| E8: control y registro propios | **Hecho sin radio**: un solo hilo lleva RRC, S1AP y el socket del MME, donde había cuatro que se pasaban mensajes por las colas de OAI. `docker stop` ya cierra bien el eNB. No mejora velocidad ni conexión ([control](docs/control.md)) |
| E8: información de sistema y transformada propias | **Hecho sin radio**: emiten lo mismo que las de OAI, byte a byte y bit a bit. No mejoran velocidad ni conexión ([capa de radio](docs/capa-radio.md#información-de-sistema-y-transformada-25-12-2026)). Falta el campo |
| E5, resto de E6, E7 y E8 | Pendientes de campo o desarrollo. Detalle y comprobaciones en el [plan](docs/plan.md) |

Lo que funcionó, lo que falló y la configuración exacta de campo están en la [referencia](docs/referencia-campo.md). Es la vara con la que se mide cada cambio.

**Qué significa «idéntico»:** la comparación se hace contra 8bb4c94 recompilado el 20-12-2026 ([manifiesto](docs/manifiesto-referencia.md)), no contra el binario que salió al aire el 16-12, porque OAI no fija la versión de asn1c, de UHD ni de los paquetes. La imagen de campo y las grabaciones del laboratorio no están disponibles. Desde O8 se usa la referencia corregida con relleno del SIB1 a cero.

## Regresión sin radio

Con las capturas de referencia `oraculo/dl/o8-22-reposo` y `oraculo/dl/o24-acceso` y las imágenes de ejecución y compilación de la misma revisión, ejecutar desde la raíz del proyecto

```bash
python3 tests/test_herramientas.py
tools/verificar-imagen.sh e7 nextgenbiot/ejecucion:e7 nextgenbiot/compilacion:e7
```

Sustituir las etiquetas por las imágenes locales que se quieran verificar. La prueba ejecuta en serie reposo, acceso hasta el ACK simulado del Msg4, X300 simulado y dos desbordamientos. Después exige que ambos receptores decodifiquen 170 bloques limpios cada uno sin errores. Guarda una carpeta nueva en `oraculo/` por ejecución. Para medir sensibilidad se necesita el [barrido de subida](docs/subida.md).

El recorrido completo de un módem (acceso, NAS en los dos sentidos y liberación) se prueba con el [UE simulado](docs/ue-simulado.md):

```bash
tools/ue-simulado.sh nextgenbiot/compilacion:22.04 /tmp/ue
```

## Estructura

```
enb/                       código del eNB (deriva de OAI; OAI Public License V1.0), solo lo que compila el eNB
nb/                        núcleo propio en C++20, que va sustituyendo a OAI: comun/, phy/dl/ (bajada), phy/ul/
                           (receptor NPUSCH), rrc/ (conexiones RRC), mac/ (planificador), rlc/, s1ap/ (enlace con el MME), control/ (el hilo que une radio y MME), config/ (el .conf), registro/, sim/ (módem simulado y banco de subida) y pruebas/
enb/CMakeLists.txt         construcción del eNB (sustituye al CMake de OAI y a build_oai)
config/enb.fix21.conf.tmpl configuración del eNB usada en campo el 16-12 (de Narrowcast-NB)
docker/referencia/         construcción de referencia de 8bb4c94 (E1): la vara de medir
docker/e2/                 el eNB con la construcción nueva, en la cadena de 16.04 (comparación objeto por objeto)
docker/e3a/                el eNB en Ubuntu 22.04: etapa de compilación e imagen liviana (nextgenbiot/enb:22.04)
docker/campo/              esa imagen, preparada para los scripts de campo de Narrowcast-NB (nextgenbiot/campo:22.04)
docker/uhd/                UHD 4.10, la misma que Lain5G; se compila una sola vez
docker/candidata/          recompila solo lo que cambia, para iterar rápido
campo/                     la sesión con el X300 y el módulo: nextgen.sh (FPGA, MME, perfiles, emitir), ajustes/ e informe.py
tools/radio-falsa/         radio falsa: huella de cada subtrama transmitida, tiempos, memoria y perfil
tools/banco-subida.sh      curvas de bloques perdidos de los receptores de subida (se leen con banco_subida.py)
tools/juez-srsran.sh       decodifica la bajada propia con srsRAN 4G, con R de 1 a 128
tools/vuelta-hipertrama.sh  cruza la vuelta del H-SFN (2 h 55 min) y comprueba que emite lo mismo
tools/tiempos.py           cuánto tarda el hilo de radio por subtrama y si crece la memoria
tools/perfil.py            en qué funciones se va la CPU del hilo de radio
tools/comparar_dl.py       compara dos capturas bit a bit (oráculo DL)
tools/lista_compilada.py   lista exacta de archivos y macros que compila la referencia (para E2)
tools/e1-*.sh              ejecutan E1: construir la referencia y grabar el oráculo DL
tools/candidata.sh         compila el árbol actual y lo compara con la última versión aceptada (1-2 minutos; desde cero, unos 5)
tools/mme-minimo/          MME de prueba: el S1 Setup para que el eNB emita sin radio y, para el UE simulado, NAS y liberación
tools/ue-simulado.sh       el eNB entero contra un UE de prueba, sin radio
tools/ue-canal.py          lo mismo con mala señal: cuántos accesos conectan según la SNR
tools/ue-bateria.sh        todos los casos del UE simulado, uno tras otro
tools/nucleo.sh            construye la red de detrás para probar sin laboratorio: el fork NB-IoT de Open5GS entero (docker/nucleo)
tools/ue-avisos.py         módems simulados que se registran en ese núcleo, se duermen y devuelven pings, según la SNR
tools/nucleo-banco.py      pone a prueba el MME de ese núcleo, sin radio ni eNB: datos por NAS, rechazos y mensajes estropeados
tools/comparar_generado.py compara el código S1AP generado por dos versiones del generador
nb/pruebas/todas.sh        las pruebas que no necesitan módem simulado ni radio, varias a la vez (1-2 minutos); pasan en cada construcción
tests/                     pruebas de las herramientas (test_herramientas.py) y, con datos al azar, de los códecs RRC y S1AP (fuzz_*.py)
docs/plan.md               etapas y cómo se comprueba cada una
docs/sesion-campo.md       cómo probarlo en el laboratorio, paso a paso, y qué se ensayó sin radio
docs/configuracion.md      el .conf: qué lo detiene, qué no hace nada y la sección NB_IoT_ajustes
docs/correcciones.md       correcciones propias (O8 a O54)
docs/ue-simulado.md        UE simulado: qué recorre, casos y qué no prueba
docs/rrc.md                RRC propio: qué hace, qué ya no existe y qué pide a las capas siguientes
docs/control.md            el hilo de control: qué une, cómo se reparte con el de radio y qué se quitó de OAI
docs/rlc.md                RLC propio: qué cambia, cómo funciona y qué capas de OAI se quitaron con él
docs/mac.md                MAC propio: cómo se comprobó, qué le falta, y mejoras de subida y de acceso con sus medidas
docs/paging.md             avisos a módems dormidos: los dos ajustes, medidas contra Open5GS y qué le falta al núcleo
docs/s1ap.md               enlace con el MME propio: qué pasa cuando el MME falla, piezas y qué no hace
docs/subida.md             receptor NPUSCH nuevo: resultados, por qué y cómo se prueba
docs/radio.md              controlador del USRP, UHD 4.10 y RX OVERFLOW
docs/rendimiento.md        tiempo real: cómo se mide, qué se aceleró y qué no demuestra
docs/manifiesto-referencia.md  versiones exactas de la referencia y qué cubre el oráculo
docs/referencia-campo.md   lo que funcionó y lo que no (16-12-2026)
ORIGEN.md                  de dónde viene el código y qué se quitó
```

## Reglas

- Cada cambio se compara sin radio con la referencia (banda base DL bit a bit, IQ de subida grabadas, registro con la radio falsa) antes de llevarlo al aire.
- Las pruebas al aire solo con autorización vigente y según las reglas de emisión de Narrowcast-NB.
- La licencia de `enb/` es la OAI Public License V1.0 (`enb/LICENSE`, `enb/NOTICE.txt`). Cada archivo modificado lo indica en su cabecera.
