# Manifiesto de la referencia (E1)

La imagen `nextgenbiot/referencia:8bb4c94` se construyó el **20-12-2026** con `docker/referencia/Dockerfile`. Es **8bb4c94 recompilado hoy**, no el binario que salió al aire el 16-12: varias dependencias de OAI no tienen versión fija (asn1c, paquetes apt, UHD) y podrían diferir de las de la imagen de campo `campo-8bb4c94`.

**Hasta comparar las dos, «idéntico a lo que funcionó» significa «idéntico a 8bb4c94 recompilado el 20-12-2026».** Pendiente: cuando llegue la imagen `campo-8bb4c94` de la PC del laboratorio, pasarle el oráculo DL (reposo y acceso) contra esta referencia.

## Versiones

| Componente | Versión |
|---|---|
| Base | `ubuntu:16.04` |
| asn1c (gitlab.eurecom.fr/oai/asn1c) | `224dc1f991b7e7ad705ce92e171b942f87b7b7e7` (24-03-2017), «ASN.1 Compiler, v0.9.24» |
| gcc | 5.4.0-6ubuntu1~16.04.12 |
| cmake | 3.5.1 |
| Python | 2.7.12 y 3.5.2 |
| UHD | 3.15.0.0-release (`libuhd-dev 3.15.0.0-1-1ubuntu1~xenial1`, PPA de Ettus) |
| libconfig | 1.5-0.2 |
| libssl | 1.0.2g-1ubuntu4.20 |
| nettle | 3.2-1ubuntu0.16.04.2 |
| libsctp | 1.0.16+dfsg-3 |
| libxml2 | 2.9.3+dfsg1-1ubuntu0.7 |
| libforms (xforms) | 1.2.3-1.2 |
| castxml | 0.1+git20160202-1.1 |
| Boost | 1.58.0 |

## Compilación

- Objetivos: `lte-softmodem`, `oai_usrpdevif` y la prueba `narrowcast_sib1`.
- Bibliotecas externas enlazadas: config, crypt, crypto, ssl, nettle, sctp, xml2, forms, dl, m, pthread, rt y uhd (controlador). **No** usa protobuf (FlexRAN no se compila).
- 2784 fuentes: 2201 generadas (ASN.1 de RRC y S1AP) y unas 580 escritas a mano. De estas, 208 son del NAS del UE (`LIB_NAS_UE`).
- Las mismas 51 macros en todos los objetivos. Opciones: `-std=gnu99 -O2 -g -mavx2 -msse4.1 -mssse3 -funroll-loops -fno-strict-aliasing -fPIC` (requiere una CPU con AVX2).
- Detalle completo en `oraculo/referencia/` (no versionado): `definiciones.txt`, `usados.txt`, `generados.txt`, `fuentes_por_objetivo.json`.

## Oráculo DL de la referencia

| Modo | Capturas | Subtramas en común | Huellas distintas | Resultado |
|---|---:|---:|---:|---|
| reposo | 2 × 40 s | 26 774 | 3363 | Idénticas bit a bit |
| acceso (Msg1 en la subtrama 15 103, Msg3, ACK del Msg4) | 2 × 40 s | 26 742 | 3379 | Idénticas bit a bit |

## Versiones de la imagen de 22.04 (20-12-2026)

La base está fijada por su huella y asn1c por su commit; los paquetes de Ubuntu no. «Idéntico bit a bit» vale para estas versiones:

| Componente | Versión |
|---|---|
| Base | `ubuntu:22.04@sha256:0e0a0fc6…` |
| asn1c | `224dc1f991b7e7ad705ce92e171b942f87b7b7e7` |
| gcc / cmake / castxml / Python | 11.4.0-1ubuntu1~22.04.5 / 3.22.1 / 0.4.4 / 3.10 |
| glibc | 2.35-0ubuntu3.13 |
| libconfig / libssl / nettle | 1.5-0.4build1 / 3.0.2-0ubuntu1.31 / 3.7.3-1build2 |
| libsctp / libxml2 / libforms | 1.0.19 / 2.9.13+dfsg-1ubuntu0.14 / 1.2.3-1.6 |

## Lo que el oráculo no cubre

- **Subida.** La radio falsa entrega ruido de ±1 LSB: el eNB ejecuta la cadena de NPUSCH (hay 8198 líneas `NPUSCH-P` por captura en acceso), pero con energía 0, así que no se comprueba nada numérico. Para medir la subida hacen falta las grabaciones `ul.iq` y los `enb.log` de las sesiones del 16-12.
- **La radio, el canal y el oscilador** de un módulo real.
