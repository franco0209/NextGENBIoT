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

Se recompiló `9624c62` con la cadena local de 22.04, CMake limpio y ccache. La imagen `nextgenbiot/ejecucion:e7` reutiliza las capas de ejecución locales y sustituye el binario y el controlador. Queda por repetir la construcción completa de dependencias con el Dockerfile de E3a.

En la regresión en serie, los 27 263 bloques comunes en reposo y los 27 260 de acceso coincidieron con O8. También coincidieron los 27 260 de acceso por UHD y la bajada con dos cortes de 50,4 ms en el X300 simulado. Ambos receptores recuperaron los 170 bloques limpios. El RSS final fue de 1006 MiB en reposo y 1008 MiB en acceso. En acceso se midieron 66,4 µs de CPU media y 484 µs de CPU máxima, pero 2 de 62 876 subtramas superaron 1 ms de reloj, con un máximo de 15,33 ms. Falta medir con CPU aislada y radio física.
