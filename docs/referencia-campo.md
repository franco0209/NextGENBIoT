# Referencia: lo que funcionó y lo que falló

Esta es la base de conocimiento del proyecto. Reúne lo que se aprendió con OAI `develop-nb-iot` y su fork Narrowcast hasta el 16-12-2026. Cada cambio de nextGeNBIot se compara con este documento.

Etiquetas: **[Medido]** visto en una prueba · **[Leído]** visto en el código o en la especificación · **[Inferencia]** · **[Sin verificar]**.

## 1. Resultado de referencia (16-12-2026)

Con el fork de OAI **`8bb4c94`** («fix21») y el MME del fork de Open5GS (`2061986` CP1 y `0efff7c` CP2), el **SIM7000G se registró por radio física**: `+CEREG: 2,1` en el módem y `Attach complete` en el MME. La sesión 121242 entregó además un **datagrama UDP de 20 bytes** al PGW-U por ESM DATA TRANSPORT (CP-CIoT) [Medido].

Fuentes: `docs/fix21.md`, `docs/bitacoras/2026-12-16.md` y `docs/bitacoras/sesiones-2026-12-16.csv` de Narrowcast-NB (`origin/main`, commits `48fc23a` y `f230612`).

### Las 23 sesiones del 16-12

| Resultado | Sesiones | Dónde falla |
|---|---:|---|
| Registro completo (CEREG 1 y Attach complete) | **6** | — (primer CEREG a los 44–107 s) |
| `RX OVERFLOW`: el eNB se cae | **8** | Enlace X300 / tiempo real (de 12 a 115 s en el aire) |
| `MSG3 SIN CONFIRMAR` | **4** | Decodificación de subida (NPUSCH del Msg3) |
| `MSG4 SIN CIERRE RRC` / `NAS SIN CIERRE` | 3 | RRC y NAS (fixes anteriores a la versión final) |
| Barrido bloqueado (no se emitió) | 2 | Procedimiento de seguridad RF |

**Consecuencia para el plan:** la causa número uno de fallo es la caída de la radio (RX OVERFLOW), y la segunda es la decodificación del Msg3. Cualquier mejora debe atacar esas dos, en ese orden. En la sesión 121242, la capa física contó 385 NPUSCH fallidos y 84 correctos [Medido]. Es un conteo de bloques, no una tasa de pérdida de datagramas.

## 2. Configuración de radio probada

| Parámetro | Valor |
|---|---|
| Banda | 8 (FDD), EARFCN 3500, 930 / 885 MHz (plantilla: centro 929,9925 / 884,9925 MHz) |
| Modo de operación | **standalone**. Ancla en 931,8 / 886,8 MHz, EARFCN 3518, PCI 0 |
| Ancho de la portadora LTE de OAI | 25 PRB (OAI sigue muestreando a **7,68 MS/s**, FFT 512) |
| PRB del ancla | 22 (fijo en el código) |
| Ganancia TX | 0 dB (con escala digital `TX_SHIFT 2`, +12 dB antes de la IFFT) |
| Duración máxima | 120 s por sesión |
| PLMN | 999/70, MME con eNB `0xe00` marcado como NB-IoT, PSM y eDRX activos |
| Módem | APN `internet`, `CNBS 3`, bloqueo en EARFCN 3518 / PCI 0 |
| Host (PC labs) | eNB en las CPU 12–15 (cpuset), IRQ de la NIC en la CPU 8, `fair_server` a 0, gobernador *performance*, búferes de 32 MiB, `SYS_NICE`, `IPC_LOCK`, memlock ilimitado |

Fuente: `compose.fix21.yaml`, `config/oai/enb.fix21.conf.tmpl` y `config/oai/fix21.example.yaml` de Narrowcast-NB (`origin/main`).

## 3. Variables experimentales del fork y qué hacer con cada una

El fork controla los arreglos con **variables de entorno** (`getenv`). Algunas se leen en rutas de tiempo real; por ejemplo, `OAI_NB_UL_1807` se lee en cada subtrama de NPUSCH. La columna «En campo» indica el valor de `compose.fix21.yaml`, el único probado al aire.

| Variable | Qué hace [Leído] | En campo | Propuesta |
|---|---|---|---|
| `OAI_NB_OPMODE` | Modo del MIB-NB (`standalone`/`guardband`/in-band); sin CRS fuera de in-band; G de NPDSCH para no in-band | `standalone` | Parámetro de configuración; por defecto `standalone` |
| `OAI_NB_CRS` | Transmitir CRS LTE (solo in-band) | `0` | Derivado del modo; eliminar la variable |
| `OAI_NB_REL135` | Aleatorización de NPDSCH de SIB según Rel-13.5.0 | `1` | Siempre activo |
| `OAI_NB_TX_SHIFT` | Escala digital antes de la IFFT (+6 dB por paso, 0–5) | `2` | Parámetro; por defecto 2 |
| `OAI_NB_TX4` | Adelanto de TX de 4 subtramas (FDD, un hilo) | `1` | Por defecto |
| `OAI_NB_UL_1807` | Redemodula el Msg3 desplazando +1807,5 kHz (solo 25 PRB, FFT 512) | `1` | Por defecto con esa numerología; generalizar después (ver plan, E4) |
| `OAI_NB_UL_CFO` | Corrección de frecuencia de subida, en Hz | `0` | Parámetro; por defecto 0 |
| `OAI_NB_FIX16` | **Paquete de ~47 arreglos** de MAC, RA, HARQ, RLC y periodo NPRACH (Msg4 en n+5, R = Rmax/8, supervisor de UE, reinicio de RLC, MCS robusto de subida…) | `1` | Hacer incondicional y borrar las ramas viejas |
| `OAI_NB_NOSUP` | Apaga el supervisor de FIX16 | sin definir | Eliminar |
| `OAI_NB_USS_G8` | Espacio de búsqueda USS con G = 8 (`npdcch-StartSF-USS v8`) | `1` | Parámetro; por defecto 8 |
| `OAI_NB_CP_CIOT` | Entrega el NAS del Initial Context Setup por SRB1bis y responde sin DRB | `1` | Por defecto (eNB solo CP-CIoT) |
| `OAI_NB_TURBO2` | Segundo decodificador turbo (trellis completo) para bloques cortos como el Msg3 | `1` | Por defecto |
| `OAI_NB_UL_DUMP`, `OAI_NB_UL_DUMP_MAX` | Graba IQ de subida alrededor del Msg3 | activo | Opción de depuración |
| `OAI_NB_MSG3_MCS` | MCS del Msg3 | sin definir (2) | Parámetro; por defecto 2 |
| `OAI_NB_RAR_REP`, `OAI_NB_RAR_ADJ`, `OAI_NB_RAR_ALL`, `OAI_NB_RAR_LEAD`, `OAI_NB_RAR_R16` | Experimentos con el RAR | sin definir | Eliminar tras comprobar el oráculo |
| `OAI_NB_NPDCCH_PERSF` | Recodificar el NPDCCH en cada subtrama | sin definir | Eliminar |
| `OAI_NB_FAKE_MSG1`, `OAI_NB_FAKE_MSG1B`, `OAI_NB_FAKE_MSG3` | Inyectan en el MAC real un Msg1 (preámbulo 5, CE 0, en la subtrama indicada) y un Msg3 de 11 bytes, y dan por recibido el ACK del Msg4 | sin definir | **Conservar como ganchos de prueba**: el oráculo DL de acceso los usa para cubrir RAR, DCI del Msg3 y Msg4 |

## 4. Correcciones previas (O1–O7)

Documentadas en `docs/fork-oai/` de Narrowcast-NB. Todas forman parte de `8bb4c94`.

| Corr. | Qué arregla | Base |
|---|---|---|
| O1 | S1AP: no descartar el Initial Context Setup Request por el IE Masked-IMEISV | TS 36.413 (criticidad *ignore*) [Medido en laboratorio] |
| O2 | MIB-NB: `eutra-CRS-SequenceInfo` según el PRB del ancla; `N_RB_DL` llega a RRC | TS 36.213, Tabla 16.0-1. **La tabla se reconstruyó de memoria: falta contrastarla con el PDF** |
| O3 | SIB1-NB con la banda, PLMN, TAC y celda reales | TS 36.331 [Medido con receptor independiente] |
| O4 | NPDSCH/NPDCCH sin escribir sobre las NRS | TS 36.211 [Medido con ruido simulado] |
| O5 | Rotación de fase in-band | TS 36.211 §10.2.8 [Medido con receptor independiente]. En standalone no se usa |
| O6 | Acceso aleatorio: detección NPRACH por correlación, CE 0, MCS, repeticiones y tiempos del RAR, plantillas | TS 36.211 §10.1.6, TS 36.213 §16.4.1 y §16.6 |
| O7 | X300: lectura RX completa y parada limpia | Operativo. **No elimina la causa de las lecturas cortas** |

## 5. Problemas conocidos (siguen abiertos en `8bb4c94`)

| Problema | Base |
|---|---|
| Caídas por RX OVERFLOW con el X300 por 1 GbE (tarjeta Realtek RTL8168h, anillos de 256) | [Medido] 8 de 23 sesiones. Causa sin demostrar |
| Decodificación débil del NPUSCH (385 fallidos / 84 correctos en la sesión 121242) | [Medido] |
| RNTI temporal fijo `0x0101`: un solo UE por arranque | [Leído] |
| Sin estimación de avance temporal en NPRACH | [Leído] |
| Paging: manejador S1AP vacío y RRC «not yet implemented» | [Leído] |
| Tras el primer UDP, un segundo acceso con cabecera NAS `0x5` que el MME rechaza | [Medido] sesión 121242 |
| SIGSEGV si se inyecta RRC antes de ~40 s (solo laboratorio) | [Medido] |
| Imagen de ~5,3 GB, Ubuntu 16.04, UHD 3.15 | [Medido] |

## 6. Herramientas de verificación disponibles

- `tests/narrowcast/` del fork: MIB/SIB1 contra el ASN.1 de OAI, lector X300 con flujo UHD simulado, adelanto de TX [Medido al construir].
- `lab/oai-fakerf/` de Narrowcast-NB: OAI con radio falsa y un inyector RRC registra un nodo contra el núcleo real.
- Receptor independiente: `npdsch_ue` de srsRAN 4G 23.11 decodificó MIB, SIB1 y SIB2 de la captura de la radio falsa.
- `conformance/bench_cp.py` de Narrowcast-NB: entrega UDP por CP-CIoT con UE y eNB emulados.
- Grabaciones IQ de subida del 16-12 (`OAI_NB_UL_DUMP`), **en la PC del laboratorio, fuera de Git**.
