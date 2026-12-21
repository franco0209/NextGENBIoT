# Tiempo real: cuánto tarda el hilo de radio y qué se ha acelerado

Un solo hilo lee la radio, procesa la subida, planifica, modula la bajada y transmite. Tiene **1 ms por subtrama**. Si se pasa, la siguiente lectura llega tarde y las muestras se acumulan. El envío sale con 4 subtramas de adelanto, así que un retraso de más de unos 3 ms llega tarde al USRP.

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
