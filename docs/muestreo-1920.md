# Muestrear a 1,92 MS/s (E6)

**Integrado y probado en simulación.** El valor predeterminado sigue siendo
7,68 MS/s. El estudio original se hizo sobre `64c2a76` el 21-12-2026.

## Configuración

En la sección de la portadora, usar `N_RB_DL = 6;` y, para conservar el
canal de 931,800 MHz de la plantilla, `downlink_frequency = 931342500L;`.
La frecuencia del centro se configura explícitamente. Cambiar solo el
número de PRB desplaza el canal. La separación de subida sigue en −45 MHz.

Se requieren los valores por defecto de modo standalone, receptor nuevo y
`ul_msg3_1807 = true`. Aunque conserve el nombre histórico, este ajuste
activa también la mezcla a 457,5 kHz. Se rechaza `tx_escala = 0`.
Con 6 PRB la bajada resta un paso de escala automáticamente, de modo que
el valor configurado 2 se convierte en 1. No hay que restarlo a mano.
La potencia radiada queda pendiente de medir.

## Qué se gana

| Por sentido | 7,68 MS/s | 1,92 MS/s | |
|---|---:|---:|---|
| Datos con el X300 | 246 Mbit/s | 61 Mbit/s | 4 veces menos, [Calculado] |
| Paquetes de recepción por segundo, con el límite anterior | 21 100 | 10 000 | 2 veces menos |
| Paquetes de recepción por segundo, sin el límite de 100 µs | 21 100 | 5 300 | 4 veces menos |
| Pausa que absorbe el anillo de 256 paquetes de la tarjeta de campo | 12 ms | 48 ms sin el límite | [Calculado] |
| CPU media por subtrama en reposo, con la radio falsa | 99 µs | 26 µs | [Medido] 21-12-2026, ver abajo |
| CPU en la subtrama que procesa el NPRACH (mediana) | 421 µs | 167 µs | [Medido] |

- A 1,92 MS/s el controlador deja que UHD elija el tamaño de paquete.
  En el X300 simulado se observaron 364 muestras en vez de 192. El adelanto
  de transmisión pasa de 50 a 13 muestras para aproximar el mismo tiempo.
- **La cifra de CPU favorece a 1,92.** Con el prototipo se midió que más de la mitad del tiempo a 7,68 es de la propia radio falsa. Las cifras de la tabla ya incluyen el detector NPRACH: una captura de 14 s en modo acelerado por tasa, a solas, sin contar los primeros 5 s de señal (45 201 y 182 501 subtramas; máximos de 981 y 438 µs). `tools/tiempos.py` supone 7,68 MS/s: a 1,92, usar `--desde 9600000 --periodo 0` y dividir entre 4 el crecimiento de memoria.
- **No demuestra que cure los RX OVERFLOW.** Reduce la carga sobre la tarjeta de red, que es la sospecha principal. Solo el campo lo dirá.

## Qué se comprobó con el prototipo

Rejilla de 6 PRB, FFT de 128 y el ancla en el PRB 5. Solo cambiaron el PRB ancla en la bajada y la configuración.

- **Emite lo mismo.** Vistas como las vería un módem, 1000 subtramas (NPSS, NSSS, MIB y SIB) coinciden con las de 7,68 MS/s con un error del 0,15 %, 0,23 % en la peor. La fase no salta entre símbolos (0,04° como mucho). El RAR y el Msg4 no caen en esa ventana, aunque el acceso simulado termina y en las mismas subtramas.
- **El controlador real funciona a ese ritmo** con el X300 simulado: 0 fallos.

## Decisiones

**La portadora, a 457,5 kHz del centro y no en el centro.** El plan decía centrarla. Pero en el centro cae la fuga del oscilador, y la imagen de I/Q queda sobre la propia portadora. Con el ancla en el PRB 5, las dos quedan fuera, como ahora. Para seguir en 931,800 MHz, la frecuencia de bajada pasa de 929,9925 a **931,3425 MHz**. La separación de subida no cambia.

## Verificación de la bajada

Con las imágenes de una construcción desde cero, sin radio física, ejecutar desde
la raíz con Python 3 y NumPy. Repetir con `IQ_DESDE_S=10` para la ventana
anterior al acceso. La ventana de 15 s incluye el RAR y Msg4.

```sh
export HERRAMIENTAS=nextgenbiot/compilacion:22.04
export IQ_DESDE_S=15
for prb in 25 6; do
  PRB=$prb SIN_RITMO=1 bash tools/e1-oraculo-dl.sh nextgenbiot/enb:22.04 \
    "oraculo/acceso-$prb-$IQ_DESDE_S" 25 acceso
done
python3 tools/comparar_tasas.py "oraculo/acceso-25-$IQ_DESDE_S" "oraculo/acceso-6-$IQ_DESDE_S"
```

El comparador extrae las 12 subportadoras de cada símbolo y compensa la fase
de los prefijos. No ajusta la ganancia entre capturas. Como criterio de
regresión del banco exige menos del 1 % de error RMS global y por subtrama.
En las ventanas de 1000 subtramas de los segundos 10 y 15 se obtuvo 0,174 %
global y 0,285 % máximo. En ambas tasas el MAC inyectó Msg1 en la subtrama
15103 y Msg3 en la 15359. A 7,68 MS/s coincidieron los 37 306 bloques
comunes con O8 desde la muestra 38 400 000.

A 1,92 MS/s en reposo, el controlador con UHD y X300 simulado coincidió
bit a bit con la radio falsa en 141 803 bloques comunes en modo acelerado.
En una ejecución de 27 s a
ritmo real con `RADIO=x300 SIN_RITMO=0 PRB=6 X300_DESBORDES=6.5,9` se
recuperaron dos cortes de 50,7 ms. Hubo cero fallos del simulador y
coincidieron los 13 418 bloques comunes desde la muestra 9 600 000.
El acceso inyectado no prueba el registro de un módem físico. La señal de subida
a través del eNB entero la prueba el [UE simulado](ue-simulado.md)
(`PRB=6 tools/ue-simulado.sh`): acceso, NAS en los dos sentidos y liberación, a
1,92 MS/s y a 7,68, con las mismas exigencias (21-12-2026).

Estas cifras, salvo la comparación con O8 de 37 306 bloques, son de la imagen
construida desde cero. Con ella pasa también la regresión a 7,68 MS/s:
idéntica a O8 en reposo (44 071 bloques), acceso (42 296) y X300 simulado
(35 699), planificador en 1152 celdas, vuelta de la hipertrama y subida
limpia. El caso `desborde` a 7,68 emitió lo mismo y se recuperó de los dos
cortes, pero tuvo dos envíos tardíos: [no es una regresión](rendimiento.md#envíos-tardíos-antes-y-después-de-192-mss).

## Detector NPRACH a 1,92 MS/s

El detector entrega 240 kHz al correlador. A 7,68 MS/s diezma por 32
con 257 coeficientes. A 1,92 MS/s diezma por 8 con 65 coeficientes y
mezcla a 457,5 kHz. Se mantienen el corte de 110 kHz, la duración del
filtro y los umbrales de decisión.

En `python3 enb/tests/narrowcast/exactitud.py` se alternan ambas tasas
con los 48 índices de preámbulo, distintos retardos, errores de frecuencia
de hasta ±180 Hz y ventanas que cruzan el final del búfer circular.
Por tasa se identificaron 240 de 240 preámbulos y hubo cero falsas alarmas
en 240 ventanas de ruido gaussiano. A 7,68 MS/s los 480 casos de la
referencia de campo mantienen resultados idénticos bit a bit. Estas
pruebas no miden la sensibilidad en campo.
