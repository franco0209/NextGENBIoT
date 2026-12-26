/* nextGeNBIot: el registro del eNB. Cada llamada es una línea por la salida estándar, entera aunque escriban dos hilos a la vez.
 *
 * El aspecto es el de OAI, «[CAPA][NIVEL][función] texto», porque lo leen los guiones de campo y las herramientas. Qué se ve de
 * cada capa lo dice el .conf (docs/configuracion.md). */
#ifndef NB_REGISTRO_H
#define NB_REGISTRO_H
#ifdef __cplusplus
extern "C" {
#endif

typedef enum { PHY, MAC, RRC, S1AP, HW, ENB, NB_LOG_CAPAS } nb_log_capa_t;
/* Los niveles del .conf: 0 (emerg) a 9 (trace) */
enum { NB_LOG_ERROR = 3, NB_LOG_AVISO = 4, NB_LOG_NOTA = 5, NB_LOG_INFO = 6, NB_LOG_DETALLE = 7 };
/* Lo que lleva cada línea además del texto */
enum { NB_LOG_COLOR = 0x01, NB_LOG_CAPA = 0x04, NB_LOG_NIVEL = 0x10, NB_LOG_FUNCION = 0x20, NB_LOG_SITIO = 0x40 };

/* Antes de crear hilos. El tope vale para todas las capas y su detalle se suma al de cada una */
void nb_log_tope(int nivel, int detalle);
void nb_log_de_capa(nb_log_capa_t capa, int nivel, int detalle);

void nb_registrar(nb_log_capa_t capa, int nivel, const char *archivo, int linea, const char *funcion, const char *formato, ...)
    __attribute__((format(printf, 6, 7)));

#define NB_LOG_(capa, nivel, ...) nb_registrar(capa, nivel, __FILE__, __LINE__, __func__, __VA_ARGS__)
#define LOG_E(capa, ...) NB_LOG_(capa, NB_LOG_ERROR, __VA_ARGS__)
#define LOG_W(capa, ...) NB_LOG_(capa, NB_LOG_AVISO, __VA_ARGS__)
#define LOG_N(capa, ...) NB_LOG_(capa, NB_LOG_NOTA, __VA_ARGS__)
#define LOG_I(capa, ...) NB_LOG_(capa, NB_LOG_INFO, __VA_ARGS__)
#define LOG_D(capa, ...) NB_LOG_(capa, NB_LOG_DETALLE, __VA_ARGS__)

#ifdef __cplusplus
}
#endif
#endif
