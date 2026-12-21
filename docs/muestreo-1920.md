# Muestrear a 1,92 MS/s: estudio previo (E6)

**Conclusión: es viable y la bajada ya está casi hecha.** El trabajo está en la subida y en el detector NPRACH, que hoy solo aceptan 7,68 MS/s. Base: [Medido] con un prototipo desechable sobre `64c2a76`, sin radio (21-12-2026). El código del proyecto no ha cambiado.

Solo vale para standalone. In-band y banda de guarda necesitan la rejilla LTE completa.

## Qué se gana

| Por sentido | 7,68 MS/s | 1,92 MS/s | |
|---|---:|---:|---|
| Datos con el X300 | 246 Mbit/s | 61 Mbit/s | 4 veces menos, [Calculado] |
| Paquetes de recepción por segundo, con el controlador actual | 21 100 | 10 000 | 2 veces menos |
| Paquetes de recepción por segundo, sin el límite de 100 µs | 21 100 | 5 300 | 4 veces menos |
| Pausa que absorbe el anillo de 256 paquetes de la tarjeta de campo | 12 ms | 26 ms (48 sin el límite) | [Calculado] |
| CPU media por subtrama en reposo, con la radio falsa | 103 µs | 23 µs | [Medido], ver abajo |

- **El controlador limita cada paquete a 100 µs de señal** (`spp` en `usrp_lib.cpp`). A 1,92 MS/s son 192 muestras y no las 364 que caben. Hay que quitar ese límite para ganar todo. Cada paquete pasaría a durar 190 µs, poco frente a los 4 ms de adelanto del envío.
- **La cifra de CPU favorece a 1,92.** Más de la mitad de los 103 µs son de la propia radio falsa, y el prototipo no ejecuta el detector NPRACH.
- **No demuestra que cure los RX OVERFLOW.** Reduce la carga sobre la tarjeta de red, que es la sospecha principal. Solo el campo lo dirá.

## Qué se comprobó con el prototipo

Rejilla de 6 PRB, FFT de 128 y el ancla en el PRB 5. Solo cambiaron el PRB ancla en la bajada y la configuración.

- **Emite lo mismo.** Vistas como las vería un módem, 1000 subtramas (NPSS, NSSS, MIB y SIB) coinciden con las de 7,68 MS/s con un error del 0,15 %, 0,23 % en la peor. La fase no salta entre símbolos (0,04° como mucho). El RAR y el Msg4 no caen en esa ventana, aunque el acceso simulado termina y en las mismas subtramas.
- **El controlador real funciona a ese ritmo** con el X300 simulado: 0 fallos.

## Decisiones

**La portadora, a 457,5 kHz del centro y no en el centro.** El plan decía centrarla. Pero en el centro cae la fuga del oscilador, y la imagen de I/Q queda sobre la propia portadora. Con el ancla en el PRB 5, las dos quedan fuera, como ahora. Para seguir en 931,800 MHz, la frecuencia de bajada pasa de 929,9925 a **931,3425 MHz**. La separación de subida no cambia.

**Cuidado con la potencia: sale 6 dB más fuerte con los mismos ajustes.** La IFFT de 128 da el doble de amplitud que la de 512 [Medido]. Para emitir lo mismo que hoy, `tx_escala` tiene que bajar de 2 a 1. El programa debería compensarlo solo.

## Qué hay que cambiar

| Pieza | Hoy | Trabajo |
|---|---|---|
| Bajada (`nb/phy/dl`) | Admite ya 128 y 6 PRB | Elegir el PRB ancla y compensar los 6 dB |
| Subida nueva (`nb/phy/ul`) | 512 muestras y 1807,5 kHz fijos | Hacer variables el tamaño y la frecuencia. El banco también tiene que simular 1,92 MS/s |
| NPRACH | Con otro ritmo, `process_nprach_NB_IoT` devuelve 0 **sin avisar**: nadie podría entrar | Diezmar entre 4 en vez de 16, con un filtro nuevo, y comparar detección y falsas alarmas con las de 7,68 |
| Receptor heredado | Exige 25 PRB | No se lleva a 1,92: el eNB debe rechazar `heredado` y `ambos` con un mensaje |
| Controlador del USRP | Límite de 100 µs. `tx_forward_nsamps` queda sin valor a 1,92 (a 7,68 son 50 muestras, 6,5 µs) | Quitar el límite y poner 12 o 13 muestras |
| Herramientas | El oráculo exige bits idénticos, y a otro ritmo no puede haberlos | Comparar símbolo a símbolo, como en este estudio |

## Orden propuesto

1. Subida nueva a los dos ritmos: a 7,68 los resultados no pueden cambiar, y a 1,92 las curvas del banco tienen que ser las mismas.
2. NPRACH a 1,92.
3. Opción de configuración, compensación de potencia, controlador y comparador de bajada en `tools/`.
4. Campo. Los 7,68 MS/s siguen por defecto hasta que el SIM7000G entre a 1,92.
