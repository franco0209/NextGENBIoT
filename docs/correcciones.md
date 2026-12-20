# Correcciones de nextGeNBIot

Continúan la numeración de las del fork de Narrowcast-NB (O1–O7, en `docs/fork-oai/` de ese repositorio). Cada una dice qué estaba mal, cómo se encontró, qué se cambió y cómo se comprobó.

## O8 — SIB1-NB: relleno a cero hasta el TBS (lectura fuera de búfer)

**Estado: corregido y verificado sin radio (20-12-2026). Cambia lo que se emite en las subtramas del SIB1 y falta validarlo en campo.**

**Cómo se encontró.** Al compilar en Ubuntu 22.04 (E3a), el oráculo DL dejó de dar idéntico frente a la referencia. Las diferencias estaban solo en la subtrama 4 de las tramas pares, en bloques de 8, es decir, en el SIB1-NB. Un volcado temporal de la codificación del SIB1 en las dos cadenas mostró que los bytes de entrada eran iguales hasta el 32 y distintos después.

**Qué estaba mal [Medido].**
- La celda anuncia un SIB1-NB con **TBS de 680 bits** (85 bytes; `schedulingInfoSIB1` 9–11 en TS 36.213, Tabla 16.4.1.5.2-1). La capa física lee TBS/8 = 85 bytes del búfer del SIB1.
- RRC reservaba ese búfer con `malloc16(32)` (`NBIOT_BCCH_BYTES`), sin ponerlo a cero. El mensaje ASN.1 ocupa 18 bytes.
- Los bytes 32 a 84 se leían de la memoria vecina del montón: encabezados de otros bloques de malloc (`0x55` en el byte 40 con gcc 5; `0x25` en el 72 con gcc 11). **El binario de campo transmitía ese relleno.** El SIM7000G lo toleró, porque el receptor deja de leer al terminar el mensaje ASN.1, pero es una lectura fuera de búfer y cambia con el compilador, la biblioteca C o la configuración.
- El búfer del SIB2/3-NB tenía el mismo defecto potencial (`malloc16(64)`, sin cero), aunque con la configuración actual no se notaba.

**Qué se cambió.** `NBIOT_BCCH_TB_BYTES = 85` (TBS máximo). Los búferes del SIB1-NB y del SIB2/3-NB tienen ese tamaño y se ponen a cero al reservarse; el del SIB1 también antes de cada regeneración (al cambiar los 8 bits altos del H-SFN). El del MIB-NB se pone a cero por higiene. Archivos: `enb/openair2/RRC/LITE/defs_NB_IoT.h` y `rrc_eNB.c`.

**Cómo se comprueba.**
- `tests/narrowcast/run.py`: tras ensuciar el búfer y regenerar el SIB1, todo lo que va después del mensaje queda a cero.
- **Oráculo DL [Medido]:**
  - 16.04 con O8 frente a la referencia: solo cambian subtramas del SIB1 (658 de 26 400 en reposo y 668 de 26 756 en acceso; ninguna fuera de la subtrama 4 de las tramas pares).
  - **22.04 con O8 frente a 16.04 con O8: idéntico bit a bit** en reposo (26 400) y en acceso (27 089).
  - Esa basura era la única diferencia entre los dos compiladores.

**Pendiente.** Una sesión de campo con O8: el SIB1 que recibe el módulo cambia (el relleno pasa de restos del montón a ceros).
