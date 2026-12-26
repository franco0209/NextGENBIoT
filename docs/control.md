# Control y registro propios

Sustituyen a las tareas de OAI, a las colas con que se hablaban (ITTI) y a su registro (25-12-2026).

## Qué se nota y qué no

Medido el 25-12-2026 sin radio, contra la versión anterior (`3a90d97`).

| | Antes | Ahora |
|---|---|---|
| Memoria del eNB en marcha | 76 MB | **32 MB** |
| Procesos e hilos | 2 y 7 | **1 y 2** |
| Ejecutable | 2,8 MB | **2,1 MB** |
| Desde que se lanza hasta que busca al MME, sin contar la radio | 1,1 s | **0,02 s** |
| `docker stop` ([O53](correcciones.md)) | no hacía caso: a los 10 s Docker lo mataba | se cierra bien en 0,5 s |
| Código | | **unas 8 000 líneas menos** |
| CPU del hilo de radio, por subtrama | 67,4 µs | 69,1 µs |

**No hace el eNB más rápido ni le da más alcance.** La diferencia de CPU es del 2 % y sobran más de 900 µs por subtrama; de dónde sale no se ha buscado.

## Cómo funciona

```
hilo de radio ──cola──> hilo de control ──SCTP──> MME
 (MAC, RLC)   <──cola──  (RRC, S1AP)    <──SCTP──
```

- **Dos hilos.** El de radio no espera nunca por el otro: deja lo suyo en una cola sin cerrojos (`nb/mac/cola.hpp`) y sigue. El de control duerme hasta que hay algo del MME, de la radio, una señal o un plazo que vence.
- **RRC y S1AP se llaman directamente,** sin mensajes ni copias. Hay un caso delicado: S1AP puede pedir que se suelte un módem mientras el RRC está a mitad de algo con él. Esas órdenes se apuntan y se cumplen al acabar cada suceso.
- **Si el control se retrasa,** la cola admite 192 mensajes. Después no se contesta a los módems nuevos, que vuelven a intentarlo, y se pierden mensajes de subida, que quedan en el registro. El aviso de que un módem se ha ido tiene siempre sitio, uno por módem: si se perdiera, su conexión quedaría colgada.
- **La celda se configura antes de crear el hilo de radio** ([O52](correcciones.md)).

| Archivo | Qué hace |
|---|---|
| `nb/control/nb_control.cpp` | El hilo de control |
| `nb/registro/nb_registro.cpp` | Las líneas del registro, con el aspecto de las de OAI: las leen los guiones de campo |
| `nb/pruebas/control.cpp` | Pruebas con los núcleos RRC y S1AP de verdad, y el socket, el ASN.1 y el MAC de mentira |
| `enb/targets/RT/USER/lte-softmodem.c` | El programa principal |

En el registro cambian los nombres de función de las líneas de S1AP, y `[EMU]` ya no sale.

## Cómo se comprobó

- Construcción desde cero: bajada idéntica bit a bit en reposo, con accesos, con el X300 simulado y con dos RX OVERFLOW.
- El módem simulado: 108 de 108 casos (54, a 25 y a 6 PRB), y otros 54 con el eNB bajo AddressSanitizer.
- Contra el fork de Open5GS, a 40 y a 0 dB: vuelven los 72 pings a doce módems.
- El Msg4, que ahora codifica `codec_nb.c`, es igual byte a byte que el del código de OAI.
- `nb/pruebas/control.cpp` pasa también con ThreadSanitizer.
- 8 millones de mensajes RRC y S1AP al azar, sin fallos (`tests/fuzz_*.py`).
- La primera versión rechazaba mensajes de subida de más de 1600 bytes. Lo encontró la batería; ahora el límite es el del RLC, 4000, y hay un caso en la prueba.

## Qué se quitó

`common/utils/itti`, `liblfds`, el registro y el VCD de OAI, los mensajes de `openair2/COMMON`, las tareas `ENB_APP`, `RRC`, `S1AP` y `L2L1`, y el proceso auxiliar para lanzar órdenes al sistema, que nadie usaba. Para compilar ya no hace falta `castxml`.
