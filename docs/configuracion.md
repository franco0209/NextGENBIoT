# Configuración NB-IoT del eNB

Para 6 PRB, consultar [configuración y compensación de potencia a 1,92 MS/s](muestreo-1920.md#configuración). La plantilla sigue en 25 PRB por defecto al generarla con el oráculo.

Desde E4, los ajustes que el fork activaba con variables `OAI_NB_*` se leen del `.conf` del eNB, en una sección opcional `NB_IoT_ajustes`. **Sin esa sección, el eNB usa la configuración probada al aire el 16-12-2026** con el SIM7000G ([referencia](referencia-campo.md)), con una excepción: el receptor de subida es el nuevo, aún sin validar en campo. `ul_receptor = "heredado"` vuelve al de entonces. Las variables de entorno ya no se leen.

El eNB valida la sección al arrancar. Una clave desconocida, un tipo equivocado o un valor fuera de rango lo detienen con un mensaje: así una errata no pasa desapercibida. También escribe una línea con los ajustes vigentes:

```
[nextGeNBIot] ajustes NB-IoT: modo=standalone crs=0 rel13_5=1 tx_shift=2 tx_lead4=1 ul_1807=1 ul_cfo=0 turbo2=1 uss_g8=1 cp_ciot=1 msg3_mcs=2 ul_receptor=nuevo ul_en_nprach=0 ul_adaptativa=0 volcado_ul=no
```

## Claves

| Clave | Tipo | Por defecto | Qué hace | Antes |
|---|---|---|---|---|
| `modo_operacion` | texto | `"standalone"` | Modo del MIB-NB: `"inband"`, `"guardband"` o `"standalone"` | `OAI_NB_OPMODE` |
| `crs_lte` | booleano | `false` | Transmitir CRS LTE (solo in-band) | `OAI_NB_CRS` |
| `sib_rel13_5` | booleano | `true` | Aleatorización de los SIB según Rel-13.5.0 | `OAI_NB_REL135` |
| `tx_escala` | entero 0–5 | `2` | Escala digital antes de la IFFT, +6 dB por paso | `OAI_NB_TX_SHIFT` |
| `tx_adelanto_4` | booleano | `true` | Adelanto de transmisión de 4 subtramas (FDD, un hilo) | `OAI_NB_TX4` |
| `ul_receptor` | texto | `"nuevo"` | Receptor NPUSCH: `"nuevo"` ([subida](subida.md)), `"heredado"` (el de campo del 16-12) o `"ambos"` (ejecuta los dos, entrega el bloque que consiga cualquiera y lleva la cuenta en el registro) | — |
| `ul_msg3_1807` | booleano | `true` | Mezcla a +1807,5 kHz (25 PRB) o +457,5 kHz (6 PRB, obligatorio) | `OAI_NB_UL_1807` |
| `ul_cfo_hz` | número | `0` | Corrección de frecuencia de subida, en Hz | `OAI_NB_UL_CFO` |
| `ul_en_nprach` | booleano | `false` | Concede los datos de subida por el tono más alejado del NPRACH y los sigue recibiendo mientras dura. Más rápido, pero sin probar con un módem real ([medidas](mac.md#subida-durante-el-nprach)). Si el NPRACH ocupa los doce tonos no hace nada | — |
| `ul_adaptativa` | booleano | `false` | Duración de cada concesión de subida según la SNR que mide el receptor nuevo; con el heredado no hace nada. Sin probar con un módem real ([medidas](mac.md#concesiones-según-la-señal)) | — |
| `ul_turbo2` | booleano | `true` | Segundo decodificador turbo para bloques cortos | `OAI_NB_TURBO2` |
| `uss_g8` | booleano | `true` | Espacio de búsqueda USS con G = 8 | `OAI_NB_USS_G8` |
| `cp_ciot` | booleano | `true` | Datos por NAS (CP-CIoT), sin DRB. Es lo único que hay: con `false` el eNB no arranca ([RRC](rrc.md)) | `OAI_NB_CP_CIOT` |
| `msg3_mcs` | entero 0–7 | `2` | MCS del Msg3 | `OAI_NB_MSG3_MCS` |
| `depuracion.volcado_ul` | texto | sin volcado | Archivo donde grabar IQ de subida alrededor del Msg3 | `OAI_NB_UL_DUMP` |
| `depuracion.volcado_ul_max` | entero | `4000` | Máximo de subtramas grabadas | `OAI_NB_UL_DUMP_MAX` |
| `pruebas.msg1_falso` | entero | apagado | Inyecta un Msg1 en esa subtrama (solo pruebas sin radio) | `OAI_NB_FAKE_MSG1` |
| `pruebas.msg1b_falso` | entero | apagado | Segundo Msg1 | `OAI_NB_FAKE_MSG1B` |
| `pruebas.hsfn_inicial` | entero 0–1023 | `0` | H-SFN al arrancar, para probar la vuelta de la hipertrama ([O23](correcciones.md)) sin esperar 2 h 55 min | — |
| `pruebas.msg3_falso` | booleano | `false` | Inyecta el Msg3 y da por recibido el ACK del Msg4 | `OAI_NB_FAKE_MSG3` |

**Ya no existen** (E4c): `OAI_NB_FIX16` y `OAI_NB_NOSUP` (sus arreglos están siempre activos, como en campo) y los experimentos `OAI_NB_NPDCCH_PERSF`, `OAI_NB_RAR_ALL`, `OAI_NB_RAR_R16`, `OAI_NB_RAR_REP`, `OAI_NB_RAR_ADJ` y `OAI_NB_RAR_LEAD`. El `.conf` rechaza las claves `fix16`, `supervisor` y `experimentos`.

## Ejemplo

```
NB_IoT_ajustes = {
  modo_operacion = "standalone";
  tx_escala      = 2;
  depuracion     = { volcado_ul = "/iq/ul.iq"; volcado_ul_max = 30000; };
};
```

El código está en `enb/common/utils/nb_ajustes.{h,c}` (valores por defecto) y en `enb/openair2/ENB_APP/enb_config.c` (lector). La prueba sin radio es `enb/tests/narrowcast/ajustes.py`.
