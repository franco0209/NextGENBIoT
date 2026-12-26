/* nextGeNBIot, núcleo propio: el enlace S1 con el MME (TS 36.413) visto desde el eNB. Decide cuándo conectar, cuándo repetir y
 * qué módems hay; no sabe de sockets, ASN.1 ni colas (eso es enb/openair3/S1AP), y por eso se prueba solo (nb/pruebas/s1ap.cpp).
 *
 *   Parado -> Conectando -> EsperaSetup -> Servicio
 *                ^---------- al caerse, 2 s ---------'
 *
 * Un solo MME y todo desde el hilo de control (nb/control). El tiempo entra como argumento, en ms y sin saltos atrás. */
#ifndef NB_S1AP_H
#define NB_S1AP_H
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

enum { NB_S1AP_REINTENTO_MS = 2000, NB_S1AP_ESPERA_SETUP_MS = 10000, NB_S1AP_MAX_CONEXIONES = 128 };

typedef struct {
  uint32_t enb, mme;              /* eNB-UE-S1AP-ID y MME-UE-S1AP-ID */
  int hay_mme;                    /* el MME ya ha contestado: mme vale */
  uint16_t flujo;                 /* de SCTP */
} nb_s1ap_conexion_t;

typedef struct {
  void (*conectar)(void);         /* acaba en nb_s1ap_asociado o en nb_s1ap_caido, también desde dentro */
  void (*cerrar)(void);           /* el enlace se da por perdido: soltar el socket */
  void (*pedir_setup)(void);      /* S1 Setup Request por el flujo 0 */
  void (*servicio)(int hay);
  void (*soltar)(uint32_t enb);   /* al RRC: libera ese módem. El MME ya no lo tiene */
  void (*pedir_liberacion)(const nb_s1ap_conexion_t *c); /* UE Context Release Request: el módem ya no está */
} nb_s1ap_salida_t;

int nb_s1ap_iniciar(const nb_s1ap_salida_t *s);   /* olvida todo; -1 si falta alguna función */
void nb_s1ap_arrancar(void);
void nb_s1ap_asociado(uint16_t flujos_salida, int64_t ahora);
void nb_s1ap_caido(int64_t ahora);                /* por lo que sea: cierre, corte, no hay nadie, error al enviar */
void nb_s1ap_setup(int aceptado, int espera_ms, int64_t ahora);
/* Hace lo que toque a esta hora. Devuelve cuántos ms faltan para lo siguiente, o -1 si no hay nada pendiente */
int64_t nb_s1ap_reloj(int64_t ahora);
int nb_s1ap_en_servicio(void);

/* Módems. Los punteros valen hasta la siguiente llamada */
const nb_s1ap_conexion_t *nb_s1ap_abrir(uint32_t enb);           /* NULL: sin servicio, repetida o no cabe */
/* Llega un mensaje del MME. NULL si no hay que pasarlo: no existe, el par no cuadra o se acaba de pedir que la libere */
const nb_s1ap_conexion_t *nb_s1ap_del_mme(uint32_t enb, uint32_t mme);
const nb_s1ap_conexion_t *nb_s1ap_del_rrc(uint32_t enb);         /* NULL: no existe o el MME aún no ha contestado */
const nb_s1ap_conexion_t *nb_s1ap_por_mme(uint32_t mme);
void nb_s1ap_perdida(uint32_t enb);               /* el módem ya no está: que el MME la libere */
int nb_s1ap_cerrar(uint32_t enb, nb_s1ap_conexion_t *era); /* liberada. 0 si no existía */
void nb_s1ap_soltar(uint32_t enb);                /* el MME la reinicia o no la tiene */
void nb_s1ap_soltar_todas(void);                  /* Reset de la interfaz */

/* El MME de campo no tiene el procedimiento de información ESM. Si un Attach Request sin proteger lo pide (ESM information
 * transfer flag, TS 24.301 9.9.4.5), se quita la petición. 1 si lo ha cambiado; un NAS protegido no se toca */
int nb_s1ap_sin_info_esm(uint8_t *nas, uint32_t n);

#ifdef __cplusplus
}
#endif
#endif
