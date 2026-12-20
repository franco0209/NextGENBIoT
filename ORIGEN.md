# Origen del código

El directorio `enb/` deriva de OpenAirInterface:

1. **OAI `develop-nb-iot`**, commit `677bbab27b0d1d3ca0ad54e7c32748dc64a0a690` (<https://gitlab.eurecom.fr/oai/openairinterface5g.git>). Rama experimental de 2020, sin mantenimiento.
2. **Fork de Narrowcast-NB**, <https://github.com/franco0209/oai-nbiot>, commit **`8bb4c9461169e242f7a458b2ddf69d65eb4a1c74`** («fix21», 16-12-2026). Es la versión con la que el SIM7000G se registró por radio. Incluye las correcciones O1–O7 y fix21 ([referencia](docs/referencia-campo.md)).
3. **nextGeNBIot** parte de ese árbol, importado con `git archive` sin cambios.

Licencia del código derivado: **OAI Public License V1.0** (`enb/LICENSE`, `enb/NOTICE.txt`). Se conservan las cabeceras de licencia de cada archivo. Cada archivo que modifique este proyecto lo indicará en su cabecera, como hizo el fork.

## Eliminado en E0 (sin tocar código)

Son documentación y datos que ningún archivo de construcción referencia. Se buscó cada ruta en todo el árbol, en forma literal y con las variables de CMake (`${OPENAIR3_DIR}/…`, `${OPENAIR_TARGETS}/…`).

| Ruta | Qué era | Tamaño |
|---|---|---:|
| `targets/DOCS` | Documentos de OAI (doc, pdf, docx) y el `Doxyfile` | 20 MB |
| `openair2/DOCS` | Doxygen e imágenes | 7,5 MB |
| `openair3/DOCS` | Documentos | 0,6 MB |
| `openair1/SIMULATION/LTE_PHY/Abstraction` | Datos `.mat` y scripts de MATLAB de abstracción de enlace | 31 MB |
| `targets/ARCH/EXMIMO/BITSTREAM` | Imágenes de FPGA de la tarjeta ExpressMIMO2 (no se usa) | 20 MB |

Resultado: **140 MB → 63 MB**, de 2982 a 2828 archivos. El código compilable no cambia: de 1 296 707 líneas C/C++ se pasa a 1 296 567. Las 140 que faltan son `openair2/DOCS/TEMPLATES/CODE/example_doxy.h`, una plantilla de documentación que nada incluye.

Única consecuencia: `build_oai --build-doxygen` deja de funcionar, porque usaba `targets/DOCS/Doxyfile`. La documentación de OAI sigue disponible en el fork.

`openair3/TEST` **se conserva**: el CMakeLists de OAI lo usa para las pruebas EPC (líneas 2021–2069). Se quitará en E2, junto con esos objetivos de CMake.

Para comparar con el fork: `git -C <copia de oai-nbiot> diff 8bb4c94 -- <ruta>` frente a `enb/<ruta>`.
