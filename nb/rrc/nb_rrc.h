/* nextGeNBIot, núcleo propio: conexiones RRC de NB-IoT con el plano de control de CIoT (CP-CIoT, TS 36.331 5.3 y TS
 * 24.301). Los datos van en mensajes NAS por SRB1bis: ni seguridad AS ni portadores de radio de datos.
 *
 * Aquí está solo la lógica: qué conexiones hay, en qué estado y qué se hace con cada mensaje. Entran eventos ya
 * descodificados y salen acciones por nb_rrc_salida_t. No sabe de ASN.1, de colas ni de OAI (eso es
 * enb/openair2/RRC/NB), y por eso se prueba sola (nb/pruebas/rrc.cpp).
 *
 * Todo se llama desde la tarea RRC, salvo nb_rrc_conectado, que vale desde cualquier hilo. Los punteros de los eventos y
 * de las acciones solo valen durante la llamada: quien quiera guardar un NAS, que lo copie. */
#ifndef NB_RRC_H
#define NB_RRC_H
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

enum { NB_RRC_MAX_UE = 32, NB_RRC_MAX_PORTADORES = 8, NB_RRC_S1_MIN = 0x10000, NB_RRC_SDU_MAX = 1600 /* SDU de PDCP en NB-IoT, TS 36.323 4.3.1 */ };

typedef enum { NB_RRC_ID_ALEATORIA, NB_RRC_ID_S_TMSI } nb_rrc_tipo_id_t;
typedef struct {
  nb_rrc_tipo_id_t tipo;
  uint64_t aleatoria;             /* 40 bits */
  uint8_t mmec; uint32_t m_tmsi;
} nb_rrc_identidad_t;

/* Causas del Msg3 con la numeración de NB-IoT (EstablishmentCause-NB-r13); 5..7 están reservadas */
enum { NB_RRC_CAUSA_MT_ACCESS = 0, NB_RRC_CAUSA_MO_SIGNALLING = 1, NB_RRC_CAUSA_MO_DATA = 2,
       NB_RRC_CAUSA_MO_EXCEPTION_DATA = 3, NB_RRC_CAUSA_DELAY_TOLERANT = 4 };

typedef struct {                  /* MME en el que dice estar registrado el módem (Msg5) */
  int hay, hay_mcc, hay_mnc;      /* sin MCC o sin PLMN, valen los de la celda */
  uint16_t mcc, mnc; uint8_t mnc_cifras;
  uint16_t grupo; uint8_t mmec;
} nb_rrc_mme_t;

typedef struct { const uint8_t *p; uint32_t n; } nb_rrc_nas_t;

typedef enum { NB_RRC_UL_SETUP_COMPLETE, NB_RRC_UL_NAS, NB_RRC_UL_OTRO } nb_rrc_tipo_ul_t;
typedef struct {                  /* UL-DCCH-NB ya descodificado */
  nb_rrc_tipo_ul_t tipo;
  int original;                   /* número del mensaje en la norma, para el registro */
  nb_rrc_nas_t nas;
  nb_rrc_mme_t mme;
} nb_rrc_ul_t;

typedef struct { uint8_t longitud, dir[20]; } nb_rrc_direccion_t;   /* tal como va en S1AP */
typedef struct {
  uint8_t id;                     /* E-RAB = portador EPS */
  uint32_t teid; nb_rrc_direccion_t dir;
  nb_rrc_nas_t nas;               /* NAS que lo acompaña, si lo hay */
} nb_rrc_portador_t;

typedef struct {                  /* Initial UE Message */
  uint32_t s1;                    /* lo pone el RRC: único, y nunca menor de NB_RRC_S1_MIN */
  uint16_t rnti;
  uint8_t causa;                  /* de NB-IoT, 0..7 */
  nb_rrc_identidad_t identidad;
  nb_rrc_mme_t mme;
  nb_rrc_nas_t nas;
} nb_rrc_inicial_t;

typedef struct {
  /* Radio. tx es el identificador de transacción RRC. enviar_nas devuelve 0 si pudo encolarlo */
  void (*abrir_srb)(uint16_t rnti);
  int  (*enviar_nas)(uint16_t rnti, uint8_t tx, nb_rrc_nas_t nas);
  void (*enviar_liberacion)(uint16_t rnti, uint8_t tx);
  /* S1AP. s1 es el eNB-UE-S1AP-ID */
  void (*s1_inicial)(const nb_rrc_inicial_t *m);
  void (*s1_nas)(uint32_t s1, nb_rrc_nas_t nas);
  void (*s1_nas_no_entregado)(uint32_t s1, nb_rrc_nas_t nas);
  void (*s1_contexto_hecho)(uint32_t s1, const nb_rrc_portador_t *p, int n);
  void (*s1_liberado)(uint32_t s1);
  void (*s1_perdido)(uint32_t s1);    /* la conexión ha acabado sin que la liberara el MME: que se entere */
  void (*s1_inactivo)(uint32_t s1);   /* sigue, pero sin datos: que la libere el MME si quiere */
  /* GTP-U. crear cambia el extremo de cada portador (el del MME) por el propio; devuelve cuántos ha creado, por orden */
  int  (*crear_tuneles)(uint16_t rnti, nb_rrc_portador_t *p, int n);
  void (*borrar_tuneles)(uint16_t rnti, const uint8_t *ids, int n);
  void (*aviso)(uint16_t rnti, const char *texto, int dato);
} nb_rrc_salida_t;

/* Olvida todas las conexiones. La salida se copia; no puede tener funciones nulas (-1) */
int nb_rrc_iniciar(const nb_rrc_salida_t *salida, uint32_t semilla /* del primer eNB-UE-S1AP-ID */);

/* Msg3 (RRCConnectionRequest-NB). Una petición con un RNTI o una identidad que ya tienen conexión acaba con la anterior.
 * El Msg4 lo manda el MAC por su cuenta: es el mismo para todos. -1 si no cabe */
int nb_rrc_peticion(uint16_t rnti, const nb_rrc_identidad_t *id, uint8_t causa);
/* Mensaje del módem por SRB1bis o SRB1. -1 si no toca en el estado de la conexión: se descarta */
int nb_rrc_subida(uint16_t rnti, const nb_rrc_ul_t *m);
/* El módem ya no contesta: se cierra la conexión y se avisa al MME. -1 si no hay */
int nb_rrc_perdido(uint16_t rnti);
/* Lleva un rato sin datos. La conexión sigue hasta que el MME mande liberarla. -1 si no la hay o el MME aún no la conoce */
int nb_rrc_inactivo(uint16_t rnti);

/* Del MME */
int nb_rrc_bajada_nas(uint32_t s1, nb_rrc_nas_t nas);
int nb_rrc_contexto_inicial(uint32_t s1, const nb_rrc_portador_t *p, int n);
int nb_rrc_liberar(uint32_t s1);

int nb_rrc_conectado(uint16_t rnti);

#ifdef __cplusplus
}
#endif
#endif
