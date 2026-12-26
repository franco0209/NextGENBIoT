# Configuración del eNB

El `.conf` lo lee `nb/config` (C++20) una sola vez, antes de que arranque ningún hilo. El formato (libconfig) y las claves son los de OAI, así que los `.conf` de antes siguen sirviendo. Lo que cambia es qué pasa con un error: el eNB no arranca y dice qué clave corregir.

```
[CONFIG] enb.conf: component_carriers.nprach_Periodicity = 300 no existe: use 40, 80, 160, 240, 320, 640, 1280, 2560
```

Detienen el arranque:

- una clave desconocida, un tipo equivocado o un valor que no existe;
- lo que este eNB no sabe hacer: `N_RB_DL` distinto de 6 o 25, `npusch_ack_nack_numRepetitions_NB` distinto de 1 ([O54](correcciones.md)) y un espacio de búsqueda del acceso de menos de 4 subtramas (`npdcch_NumRepetitions_RA` × `npdcch_StartSF_CSS_RA`), que la norma no admite;
- que falte `eutra_band`, `downlink_frequency`, `uplink_frequency_offset`, `Nid_cell`, `N_RB_DL`, `tx_gain`, `rx_gain`, `eNB_ID`, el MCC, el MNC, el TAC, `mme_ip_address` o `ENB_IPV4_ADDRESS_FOR_S1_MME`.

Los parámetros del SIB2 que falten toman el valor de la plantilla de campo (`config/enb.fix21.conf.tmpl`).

Las claves de LTE y las de funciones que ya no existen se aceptan y no hacen nada; al arrancar, el eNB dice cuántas hay. Son las `rach_*`, `prach_*`, `pusch_*`, `pucch_*`, `srs_*` y temporizadores sin `_NB`, `tdd_config`, `otg_config`, `rrh_gw_config` (con `rrh_gw_active = "yes"` no arranca: no hay radios remotas) y, de NB-IoT, las que el SIB2 nunca llevó (`dl_Gap*`, `npusch_srs_SubframeConfig_NB`, `nprach_rsrp_range`) y `numRepetitionsPerPreambleAttempt`, que siempre salió como 1 ([O10](correcciones.md)). Desde el [RLC propio](rlc.md), tampoco los tres plazos de `srb1_parameters` ni `ENB_PORT_FOR_S1U`.

### Qué cambia respecto al lector de OAI

Se compararon los dos con 389 variantes de la plantilla de campo (cada clave con cada valor), mirando lo que reciben RRC y S1AP, los bytes del SIB1 y del SIB2, SRB1, radio, direcciones y niveles de registro. Con la configuración de campo no cambia nada.

Con un error en el archivo, el lector de OAI ya paraba si faltaba una clave obligatoria o un valor no estaba en su lista, con una aserción y a veces sin nombrar la clave. En cambio seguía adelante, sin avisar, con una clave de más o mal escrita en una sección opcional, con un nivel de registro mal escrito y con el marcador `@MME_IP@` sin rellenar. Ahora todo eso detiene el arranque.

Y en estos casos no hacía lo que decía el archivo:

| En el `.conf` | Antes | Ahora |
|---|---|---|
| `bcch_modificationPeriodCoeff_NB` = 32, 64 o 128 | anunciaba 16 | anuncia lo escrito |
| `npdcch_StartSF_CSS_RA` = 48 | no arrancaba | 48 |
| `npdcch_StartSF_CSS_RA` = 64 | anunciaba 48 | 64 |
| `npdcch_StartSF_CSS_RA` = 128 (no existe) | anunciaba 64 | no arranca |

El código está en `nb/config/` (sin nada de OAI). La información de sistema se codifica directamente desde ella (`enb/openair2/RRC/NB/codec_si_nb.c`). La prueba es `nb/pruebas/config.cpp`: la plantilla de campo, cada valor de cada lista y los errores; se ejecuta al construir las imágenes.

### Comprobado (23-12-2026)

- Construcción desde cero: la bajada sale idéntica bit a bit, también con el X300 simulado (mismas frecuencias, ganancias y tasas que antes del cambio) y con dos RX OVERFLOW.
- Los 51 casos de la batería a 25 y 6 PRB: con los valores de campo, con `G_CSS=4 UL_EN_NPRACH=1 UL_ADAPTATIVA=1` y con el eNB entero bajo AddressSanitizer.
- `nb/pruebas/config.cpp`: 378 comprobaciones (376 desde el 25-12-2026), en cada construcción.

Sin probar: al aire, y con un `.conf` que no salga de la plantilla. Uno que tenga alguna clave que el lector no conoce y el de OAI ignoraba ahora no arranca; el mensaje dice cuál quitar.

## Ajustes NB-IoT

Para 6 PRB, consultar [configuración y compensación de potencia a 1,92 MS/s](muestreo-1920.md#configuración). La plantilla sigue en 25 PRB por defecto al generarla con el oráculo.

Desde E4, los ajustes que el fork activaba con variables `OAI_NB_*` se leen del `.conf` del eNB, en una sección opcional `NB_IoT_ajustes`. **Sin esa sección, el eNB usa la configuración probada al aire el 16-12-2026** con el SIM7000G ([referencia](referencia-campo.md)), con una excepción: el receptor de subida es el nuevo, aún sin validar en campo. `ul_receptor = "heredado"` vuelve al de entonces. Las variables de entorno ya no se leen.

La sección se valida igual que el resto. Al arrancar, el eNB escribe una línea con los ajustes vigentes:

```
[nextGeNBIot] ajustes NB-IoT: modo=standalone crs=0 rel13_5=1 tx_shift=2 tx_lead4=1 ul_cfo=0 turbo2=1 uss_g8=1 cp_ciot=1 msg3_mcs=2 ul_receptor=nuevo ul_en_nprach=0 ul_adaptativa=0 turno_sin_ack=0 inactividad=0 paging=0 volcado_ul=no
```

### Claves

| Clave | Tipo | Por defecto | Qué hace | Antes |
|---|---|---|---|---|
| `modo_operacion` | texto | `"standalone"` | Modo del MIB-NB: `"inband"`, `"guardband"` o `"standalone"` | `OAI_NB_OPMODE` |
| `crs_lte` | booleano | `false` | Transmitir CRS LTE (solo in-band) | `OAI_NB_CRS` |
| `sib_rel13_5` | booleano | `true` | Aleatorización de los SIB según Rel-13.5.0 | `OAI_NB_REL135` |
| `tx_escala` | entero 0–5 | `2` | Escala digital antes de la IFFT, +6 dB por paso | `OAI_NB_TX_SHIFT` |
| `tx_adelanto_4` | booleano | `true` | Adelanto de transmisión de 4 subtramas (FDD, un hilo) | `OAI_NB_TX4` |
| `ul_receptor` | texto | `"nuevo"` | Receptor NPUSCH: `"nuevo"` ([subida](subida.md)), `"heredado"` (el de campo del 16-12) o `"ambos"` (ejecuta los dos, entrega el bloque que consiga cualquiera y lleva la cuenta en el registro) | — |
| `ul_msg3_1807` | booleano | `true` | Se acepta por compatibilidad: siempre se mezcla a +1807,5 kHz (25 PRB) o +457,5 kHz (6 PRB). `false` se rechaza (era la demodulación de LTE de OAI) | `OAI_NB_UL_1807` |
| `ul_cfo_hz` | número | `0` | Corrección de frecuencia de subida, en Hz | `OAI_NB_UL_CFO` |
| `ul_en_nprach` | booleano | `false` | Concede los datos de subida por el tono más alejado del NPRACH y los sigue recibiendo mientras dura. Más rápido, pero sin probar con un módem real ([medidas](mac.md#subida-durante-el-nprach)). Si el NPRACH ocupa los doce tonos no hace nada | — |
| `ul_adaptativa` | booleano | `false` | Duración de cada concesión de subida según la SNR que mide el receptor nuevo; con el heredado no hace nada. Sin probar con un módem real ([medidas](mac.md#concesiones-según-la-señal)) | — |
| `turno_sin_ack` | booleano | `false` | Si no se oye el ACK del Msg4, además de repetirlo se da al módem un turno de subida por si ya está conectado. Con poca señal conectan más, y dos módems no acaban con el mismo RNTI ([O46](correcciones.md), [medidas](ue-simulado.md#el-turno-sin-ack-24-12-2026)). Sin probar con un módem real | — |
| `inactividad` | entero 0–86400 | `0` | Segundos sin datos, en ningún sentido, para pedir al MME que duerma al módem; `0`, nunca ([avisos](paging.md)). Sin probar con un módem real | — |
| `paging` | `0`, `1`, `2`, `4`, `8` | `0` | Avisar a los módems dormidos cuando los llama el MME; el número son las repeticiones del aviso, que el SIB2 anuncia. `0`: la llamada se descarta ([avisos](paging.md)). Sin probar con un módem real | — |
| `ul_turbo2` | booleano | `true` | Segundo decodificador turbo para bloques cortos | `OAI_NB_TURBO2` |
| `uss_g8` | booleano | `true` | Espacio de búsqueda USS con G = 8 | `OAI_NB_USS_G8` |
| `cp_ciot` | booleano | `true` | Datos por NAS (CP-CIoT), sin DRB. Es lo único que hay: con `false` el eNB no arranca ([RRC](rrc.md)) | `OAI_NB_CP_CIOT` |
| `msg3_mcs` | entero 0–7 | `2` | MCS del Msg3. Con `0` dura 32 ms en vez de 8 y, en simulación, conecta con unos 4 dB menos de señal ([medidas](ue-simulado.md#medidas-23-12-2026)). Sin probar con un módem real | `OAI_NB_MSG3_MCS` |
| `depuracion.volcado_ul` | texto | sin volcado | Archivo donde grabar IQ de subida alrededor del Msg3 | `OAI_NB_UL_DUMP` |
| `depuracion.volcado_ul_max` | entero | `4000` | Máximo de subtramas grabadas | `OAI_NB_UL_DUMP_MAX` |
| `pruebas.msg1_falso` | entero | apagado | Inyecta un Msg1 en esa subtrama (solo pruebas sin radio) | `OAI_NB_FAKE_MSG1` |
| `pruebas.msg1b_falso` | entero | apagado | Segundo Msg1 | `OAI_NB_FAKE_MSG1B` |
| `pruebas.hsfn_inicial` | entero 0–1023 | `0` | H-SFN al arrancar, para probar la vuelta de la hipertrama ([O23](correcciones.md)) sin esperar 2 h 55 min | — |
| `pruebas.msg3_falso` | booleano | `false` | Inyecta el Msg3 y da por recibido el ACK del Msg4 | `OAI_NB_FAKE_MSG3` |

**Ya no existen** (E4c): `OAI_NB_FIX16` y `OAI_NB_NOSUP` (sus arreglos están siempre activos, como en campo) y los experimentos `OAI_NB_NPDCCH_PERSF`, `OAI_NB_RAR_ALL`, `OAI_NB_RAR_R16`, `OAI_NB_RAR_REP`, `OAI_NB_RAR_ADJ` y `OAI_NB_RAR_LEAD`. El `.conf` rechaza las claves `fix16`, `supervisor` y `experimentos`.

### Ejemplo

```
NB_IoT_ajustes = {
  modo_operacion = "standalone";
  tx_escala      = 2;
  depuracion     = { volcado_ul = "/iq/ul.iq"; volcado_ul_max = 30000; };
};
```

Los valores por defecto están en `enb/common/utils/nb_ajustes.{h,c}`.
