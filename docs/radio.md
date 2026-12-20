# Controlador del USRP con UHD 4.10 (E3b)

La imagen `nextgenbiot/enb:22.04` ya lleva el controlador del USRP (`liboai_device.so`) y **UHD 4.10.0.0, la misma versión que Lain5G**. Ocupa 244 MB.

## Antes de usarla con el X300

1. **La FPGA tiene que ser la de UHD 4.10.** Si el X300 ya trabaja con Lain5G, es la misma. Si viene de UHD 3.15, hay que cargarla una vez, y entonces dejará de servir para la imagen antigua de 16.04.
2. Comprobarlo desde la propia imagen:
   ```
   docker run --rm --network host --entrypoint uhd_usrp_probe nextgenbiot/enb:22.04 --args type=x300
   ```
   Si la FPGA no corresponde, UHD lo dice y da el comando para cargarla (`uhd_image_loader`, también incluido). Las imágenes de FPGA no van dentro: se descargan aparte.
3. La ganancia de recepción de campo (`rx_gain = 120` en el `.conf`) equivale a 35 dB en el equipo. El máximo son 37,5 dB con una placa de 31,5 dB, porque tanto UHD 3.15 como 4.10 suman 6 dB del convertidor [Leído].

## Qué se cambió

- UHD se compila una sola vez desde su etiqueta (`docker/uhd`), porque el repositorio de Ettus solo ofrece la última versión. Solo X300 y B200.
- El controlador se compila en C++17. Dos defectos corregidos: la estructura de estado se reservaba con `calloc` aunque contiene objetos de C++, y `freq_thread` terminaba sin `return` (con gcc moderno, comportamiento indefinido).

## Cómo se prueba sin radio

`tools/radio-falsa/x300_simulado.cpp` es un **X300 simulado a nivel de UHD**. Sustituye solo la búsqueda y la apertura del equipo; el controlador y la biblioteca UHD son los reales. Entrega ruido en paquetes de 364 muestras con marca de tiempo, y comprueba lo que se transmite: marcas sin huecos ni solapes, hora de envío, escala ×16 y contenido.

```
RADIO=x300 SIN_RITMO=1 HERRAMIENTAS=nextgenbiot/compilacion:22.04 \
  tools/e1-oraculo-dl.sh nextgenbiot/enb:22.04 oraculo/dl/x300-acceso 13 acceso
```

| Comprobación (20-12-2026) | Resultado [Medido] |
|---|---|
| Bajada por el controlador real frente al oráculo, en acceso | Idéntica bit a bit (27 260 subtramas) |
| Huecos, solapes o bloques sin hora | 0 |
| Envíos tardíos al ritmo real | 0 |
| Frecuencias | 929,9925 MHz TX y 884,9925 MHz RX, las de campo |
| Ganancias y anchos de banda | TX 0 dB, RX 35 dB, 5 MHz |

## Qué no demuestra

Ni la FPGA, ni la red, ni el oscilador, ni los tiempos internos de un X300 real. **Falta una prueba con el equipo antes de dar la etapa por cerrada**, primero en recepción o con carga, según las reglas de emisión de Narrowcast-NB.
