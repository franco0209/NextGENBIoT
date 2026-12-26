# S1AP propio

Sustituye a las capas S1AP y SCTP de OAI (22-12-2026).

**Resultado: si el MME se cae, se reinicia o pierde la red, el eNB vuelve a dar servicio solo.** Antes había que reiniciarlo a mano, y dos mensajes normales del MME lo tumbaban.

| Qué le pasa al MME (UE simulado, sin radio) | Con el S1AP de OAI | Ahora |
|---|---|---|
| Se reinicia, sin módems dentro | No vuelve a conectar | En servicio 1,0 s después de volver el MME |
| Se cae de golpe | Se cree conectado; el siguiente módem se queda colgado | 1,0 s |
| Cualquiera de las dos, con un módem dentro | El módem no se libera nunca | Se libera; 1,0 s |
| Arranca después que el eNB | El eNB no llega a encender la celda | Entra en cuanto el MME escucha (hasta 2 s) |
| Rechaza el primer S1 Setup | No vuelve a conseguirlo | Lo repite en el plazo que pide el MME |
| Manda un Reset, de todo o de un módem | **El eNB se cae** | Libera lo que toca y contesta |
| Manda un Error Indication | **El eNB se cae** | Queda en el registro; si nombra a un módem, se libera |
| Un mensaje trae un elemento que el eNB no conoce | Se pierde el NAS | El NAS llega al módem |
| Corte de red de 10 s | Aguanta | Aguanta |
| Corte de red de 28 s | Aguanta: no se entera, y los módems que entran mientras tanto se quedan esperando | Lo detecta a los 16 s, libera a los módems y vuelve 1,1 s después de volver la red |

Un corte largo tira ahora las conexiones abiertas, que antes sobrevivían. A cambio, un módem que intenta entrar sin MME recibe una liberación en vez de esperar en vano, y vuelve a intentarlo. **No cambia** los kbit/s ni el tiempo de conexión con el MME en marcha.

## Piezas

| Archivo | Qué hace |
|---|---|
| `nb/s1ap/` | Núcleo en C++20: estado del enlace, reintentos y tabla de conexiones (128). Sin sockets, reloj ni ASN.1 |
| `enb/openair3/S1AP/codec_s1ap.c` | Entre los mensajes ASN.1 (asn1c) y las estructuras. Lo que viene del MME se comprueba aquí |
| `enb/openair3/S1AP/enlace_sctp.c` | El socket con el MME, sin bloquear |
| `nb/control/` | El hilo que atiende el socket y el reloj y lo une con el RRC ([control](control.md)) |

```
Parado --cada 2 s--> Conectando --> EsperaSetup --respuesta--> Servicio --caída--> Parado
```

- La celda se enciende con el primer MME y ya no se apaga: sin MME, los accesos se liberan.
- **Un solo MME.** Si la configuración lista más, se usa el primero y queda un aviso.
- El puerto propio es cualquiera, no el 36412: con uno fijo no se puede volver a conectar enseguida. **Un cortafuegos que filtre por el puerto de origen del eNB hay que cambiarlo.**
- Un elemento obligatorio que falta descarta el mensaje; uno desconocido se ignora.
- Un módem que se pierde antes de que el MME conteste se libera en el MME en cuanto este dice cómo lo llama.
- Al Attach Request sin proteger se le quita la petición de información ESM, como en la versión de campo. Aquella cambiaba un byte fijo del mensaje; ahora se busca el elemento.

## Comprobado

- Mismos mensajes hacia el MME que con la capa de OAI, byte a byte salvo los identificadores, en los 160 casos comunes del UE simulado (25 y 6 PRB). En dos, con 4 módems a la vez, cambia el orden de llegada entre módems.
- Los sucesos de la tabla están en `tools/ue-bateria.sh` (`SUCESO=`), menos los cortes de red.
- `tests/fuzz_s1ap.py`: vectores fijos y 2 millones de mensajes al azar, sin accesos fuera de sitio ni fugas.
- `nb/pruebas/s1ap.cpp`, en cada construcción.
- Con la versión final (23-12-2026): construcción desde cero con la bajada idéntica bit a bit, y los 51 casos de la batería a 25 y 6 PRB, también con el eNB entero bajo AddressSanitizer. Pasan `fuzz_asn1.py` y `fuzz_rlc.py`. Los cortes de red no entran en la batería: sus cifras son del 22-12-2026.

## Sin probar

- Con el SIM7000G, al aire.
- Los fallos del MME de la tabla, con un Open5GS de verdad: son con `tools/mme-minimo`. El registro, los avisos y el reposo sí se han probado contra el fork NB-IoT de Open5GS ([avisos](paging.md)).
- Una conexión S1 completa por IPv6.

## Lo que no hace

- Paging con el ajuste `paging` apagado: se anota y se descarta. Encendido, el módem se avisa ([avisos](paging.md)).
- Varios MME, traspasos y portadores dedicados (se contesta que no se han creado).
