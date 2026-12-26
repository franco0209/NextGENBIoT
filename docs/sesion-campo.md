# La sesión de campo con el X300 y el SIM7000G

Cómo probar en la PC del laboratorio **lo nuestro de punta a punta: este eNB y nuestro Open5GS** (la rama `cp-ciot-datos` del fork). De Narrowcast-NB solo se usan las barreras de emisión, el control del módulo y los abonados que ya tiene dados de alta, sin modificar nada. Los pasos se ensayaron sin radio, menos los que necesitan el X300 o el módulo de verdad ([ensayo](#qué-se-ensayó-y-qué-no)).

## Antes de salir

- **Autorización para emitir.** La anterior terminaba el 16-12-2026. Sin una vigente, con nombre y fecha en `data/rf-plan.yaml`, los scripts no dejan emitir.
- **El kit** (`kit-laboratorio`) en un USB: el eNB, nuestro Open5GS, las dos FPGA del X300 y una copia de `campo/` y de esta guía. Con él no hace falta internet.
- El módulo con su SIM y un cable USB de datos, y las antenas o el cable con su atenuación.

## Preparar la PC (una vez)

Desde la copia de este repositorio, o desde la carpeta del kit copiada al disco. `campo/nextgen.sh` sin nada más explica todas sus órdenes; si dice «permiso denegado», `bash campo/nextgen.sh`. Si Narrowcast-NB no está en `~/Documentos/Narrowcast-NB`, decirlo antes con `export NB_LAB=...`.

| Paso | Orden | Tiene que decir |
|---|---|---|
| 1. Cargar el kit | `campo/nextgen.sh instalar /media/.../kit-laboratorio` | `Instalado` |
| 2. Ajustes del equipo, tras cada reinicio | En Narrowcast-NB: `sudo scripts/campo/host-fix21.sh --aplicar` | CPU efectiva 8 y cuatro `runtime 0` |
| 3. FPGA del X300 | `campo/nextgen.sh fpga` | `lista para nextGeNBIot` |
| 4. Si pide grabarla | `campo/nextgen.sh fpga 4.10`; luego apagar y encender el X300, esperar 40 s y repetir el paso 3 | Lo mismo |
| 5. Nuestro núcleo | `campo/nextgen.sh nucleo nuevo` | `Nuestro núcleo en marcha` |
| 6. Repaso, sin emitir | `campo/nextgen.sh comprobar` | Todo `bien` |

**Lo más probable es que haya que grabar la FPGA.** El 16-12 el X300 llevaba la de UHD 3.15 (versión 36) y este eNB usa UHD 4.10 (versión 39), como Lain5G. Mientras lleve la nueva, la imagen de OAI del 16-12 no funciona con él; se vuelve atrás con `campo/nextgen.sh fpga 3.15`.

## Las sesiones, en este orden

Cada una cambia una sola cosa respecto a la anterior, para saber a qué echarle la culpa. Dura 120 s, y al acabar sale el informe.

```bash
campo/nextgen.sh ajustes 1      # el perfil de la tabla. Se queda puesto hasta que se cambie
campo/nextgen.sh barrido        # antes de cada sesión: escucha sin emitir y, si está libre, dice cómo confirmarlo en el plan
campo/nextgen.sh emitir         # otro barrido, módem, eNB, 120 s, apagado e informe. Al acabar, el plan vuelve a «no»
```

| | Perfil | Qué demuestra | Si no sale |
|---|---|---|---|
| **A** | `1` | Que el módulo se registra con nuestro eNB y nuestro núcleo | El informe dice en qué paso se queda. Si falta el Msg3, perfil `3`. Si llega el NAS y el registro no acaba, repetir con `campo/nextgen.sh nucleo anterior`: así se sabe si es el eNB o el núcleo |
| **B** | `1`, con `NB_UDP=1 campo/nextgen.sh emitir` | Que un dato del módulo llega a la red: `UDP recibido en PGW-U` | Seguir con C: no depende de esto |
| **C** | `2` | Lo mismo que A a 1,92 MS/s. Comparar los `RX OVERFLOW` | Seguir a 7,68 |
| **D** | `4`, o `6` si C fue mejor que A. Con `NB_UDP=1` | Que la red despierta al módulo dormido y el ping vuelve | Perfil `5` |
| **E** | `7`, solo si A sale bien. Con `NB_UDP=1` | Que el módulo acepta el [modo rápido](mac.md#del-preámbulo-al-primer-dato) | Volver al `1`. Si el Msg4 se confirma y luego se pierden bloques de subida, sospechar de `ul_en_nprach` ([por qué](mac.md#lo-que-falta-saber)) |

- **Repetir A al menos tres veces** antes de cambiar nada: el 16-12 el módulo solo se registró en 6 de 23 sesiones, y una sola no dice nada. Cuando lo hizo, tardó entre 44 y 107 s ([referencia](referencia-campo.md)).
- **Para D hace falta otra terminal** con `campo/nextgen.sh ping` abierto antes de emitir. A los 8 s sin datos el eNB duerme al módem y esa terminal le hace ping. En el informe tienen que salir `avisos emitidos` y `volvió con S-TMSI`. **Que el módem vuelva a entrar ya prueba el aviso**, aunque el ping no se conteste: no sabemos si el SIM7000G contesta pings. Con `NB_UDP=1` el módulo abre su conexión de datos, y así es más fácil que conteste.
- **D necesita que el módulo se registre pronto.** Si pasa de los 90 s, no queda tiempo para dormirlo y llamarlo: no es un fallo del aviso, hay que repetir.
- **Si el eNB se cae,** no repetir a ciegas: el informe copia el motivo.

## Qué apuntar

Del laboratorio no se puede sacar nada sin permiso (20-12-2026), así que los informes hay que leerlos allí:

- **De cada sesión:** hora, núcleo, perfil y las líneas `RESULTADO`, `Subida` y `RX OVERFLOW` del informe (`nextgen.txt`, en su carpeta de `data/campo/`). No lleva el IMSI.
- **De las que fallen,** además, en qué paso se quedan y lo que el informe dice debajo.
- Los registros completos, el plan y las grabaciones de la subida son privados. Las grabaciones ocupan casi 1 GB de memoria por sesión, en `/dev/shm/nb-campo.*`, y se pierden al apagar la PC. `emitir` avisa cuando ya no caben: borrar las que no hagan falta.

## Dejarlo como estaba

`campo/nextgen.sh nucleo anterior`, borrar `data/nextgen.conf` y, si alguien va a usar la imagen de OAI, `campo/nextgen.sh fpga 3.15`.

## Por qué hace falta `campo/`

La imagen `nextgenbiot/enb:22.04` no se podía usar tal cual con los scripts de Narrowcast-NB. `docker/campo` y `campo/nextgen.sh` resuelven lo que faltaba:

| Qué pasaba | Qué se hizo |
|---|---|
| `sesion.sh` no enciende el módem hasta leer `s1ap_eNB_handle_s1_setup_response`, que escribía el S1AP de OAI | El eNB vuelve a escribirlo al entrar en servicio |
| `barrido.sh` usa `rx_samples_to_file` de UHD, que la imagen no llevaba; y con la FPGA nueva no vale el de la antigua | Va en la imagen, de UHD 4.10 |
| Con un Docker reciente, `fix21.sh` se para sin decir nada si el contenedor del eNB no existe todavía | `emitir` lo crea antes |
| `oai-enb-start.sh` busca el eNB en la carpeta de OAI | Está ahí, con un arranque que añade los ajustes de `data/nextgen.conf` |
| `fix21.sh` solo acepta un núcleo con sus etiquetas, `campo-cp2` y `campo-f290f6a` | `nucleo nuevo` cambia a qué imagen apuntan y guarda las del 16-12 con `-anterior` detrás |
| `diagnostico.txt` busca mensajes de OAI que este eNB no escribe | `campo/informe.py` |

El panel web de Narrowcast-NB arranca la imagen antigua: usar la terminal.

## Qué se ensayó y qué no

El 25-12-2026 se pasaron en un PC sin radio los scripts de Narrowcast-NB que están en GitHub, con su Open5GS construido con su receta y `campo/nextgen.sh`. Solo se cambió una cosa: los ajustes de esa PC (procesador, búferes de red) se anotaban en vez de exigirse. En el sitio del X300 iba el [módem simulado](ue-simulado.md), y en el del módulo, un `mpremote` de mentira. Las sesiones duraron 120 s, como las de campo:

| Sesión | Resultado |
|---|---|
| Nuestro núcleo, perfil 1 (sesión A) | Registrado a los 3 s |
| Nuestro núcleo, perfil 6 (sesión D: avisos a 1,92 MS/s) | Registrado a los 3 s. Se durmió 8 veces y contestó 7 pings de 8, en 1,9 a 4,4 s; el octavo lo cortó el final de la sesión |
| Núcleo del 16-12 con el MME nuevo, perfil 4 (avisos a 7,68 MS/s) | Registrado a los 2 s. Se durmió 8 veces y contestó 7 pings de 8, en 1,8 a 4 s; el octavo lo cortó el final de la sesión |
| Núcleo del 16-12, perfil 1 | Registrado. El primer intento lo rechazó el módem simulado, porque el contador de la base de datos recién creada estaba a cero |
| Núcleo del 16-12, perfil 2 (1,92 MS/s) | Registrado a los 3 s |
| Nuestro núcleo, perfil 7 (modo rápido) | Registrado a los 3 s. Con la base de datos recién creada, a los 61 s: al módem simulado no le vale el contador a cero, y con el perfil 1 pasa lo mismo |

El barrido se probó aparte, con la UHD 4.10 de la imagen y el [X300 simulado](radio.md): captura las dos frecuencias enteras. Las respuestas de `fpga` se probaron con un X300 de mentira.

**Sin probar:** el X300 de verdad, grabar su FPGA, los tiempos de esa PC, el SIM7000G y la prueba UDP (sesión B), que necesita el módulo. El perfil 3 y el 5 usan ajustes ya [medidos con el módem simulado](ue-simulado.md), pero no se pasaron por estos scripts.
