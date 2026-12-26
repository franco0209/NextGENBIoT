/* nextGeNBIot, núcleo propio: MAC de NB-IoT para el código en C del eNB (docs/mac.md). Decide qué se emite y qué se
 * escucha en cada subtrama, y lleva el RLC de cada módem (docs/rlc.md). Un solo hilo, el de radio, salvo nb_mac_enviar,
 * nb_mac_liberar y nb_mac_avisar. */
#ifndef NB_MAC_H
#define NB_MAC_H
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

/* Concesiones de subida ------------------------------------------------------------------------------------------- */
typedef struct {
  int mcs, i_ru;      /* los campos de la DCI N0 */
  int n_ru, tbs;      /* unidades de recurso de 8 ms y bits */
} nb_mac_concesion_t;

/* Un bloque de datos que ha llegado (o no) y la SNR por tono con que lo ha medido el receptor */
void nb_mac_subida_medida(uint16_t rnti, float snr_db, int recibido);

/* Planificador ---------------------------------------------------------------------------------------------------- */
typedef struct {
  int sib1_periodo, sib1_inicio;            /* tramas: cada cuánto se repite el SIB1 y en cuál empieza */
  int si_ventana, si_cada, si_desfase, si_repeticion;   /* subtramas (si_cada, ventanas): resto de los SIB */
  int si_bits;
  const uint8_t *si;
  int css_rmax[3];                          /* espacio de búsqueda del acceso: repeticiones, por nivel de cobertura */
  int css_periodo;                          /* subtramas entre dos comienzos */
  int rar_ventana, contencion;              /* subtramas que el módem espera el RAR y, tras el Msg3, el Msg4 */
  int uss_rmax, uss_g;                      /* el de cada módem */
  int nprach_periodo, nprach_ocupa;         /* subtramas */
  int msg3_mcs;
  int tono_apartado;                        /* tono de los datos fuera del NPRACH, o -1 */
  int ul_adaptativa;
  int turno_sin_ack;                        /* sin ACK del Msg4, además de repetirlo se le da turno por si ya está conectado */
  int aviso_ciclo, aviso_rmax;              /* paging, lo del SIB2: ciclo en tramas (con nB = T) y repeticiones de la DCI */
  int inactividad;                          /* subtramas sin datos en ningún sentido para dormir a un módem; 0, nunca */
  struct {
    int sondeo;                             /* ms sin que el módem confirme lo que ya tiene para volver a preguntarle */
    int cada_pdus, cada_bytes;              /* cada cuánto se le pide que confirme, además de al final; 0, solo al final */
    int reenvios;                           /* de un mismo trozo, antes de dar la conexión por rota */
  } rlc;
} nb_mac_config_t;

/* Un módem dormido al que llama el MME */
typedef struct {
  uint16_t indice;                          /* IMSI mod 1024: dice cuándo escucha */
  uint8_t mmec; uint32_t m_tmsi;
} nb_mac_aviso_t;

/* Lo que el MAC pide al resto del eNB */
typedef struct {
  /* Empieza la conexión número conexion: los 10 bytes de su Msg4, o NULL si el Msg3 no vale */
  const uint8_t *(*msg3)(uint16_t rnti, uint32_t conexion, const uint8_t *ccch, int n);
  void (*sube)(uint16_t rnti, const uint8_t *sdu, int n);   /* un mensaje RRC del módem, entero y en orden */
  void (*perdido)(uint16_t rnti);   /* conectado, pero ya no contesta o no confirma nada: que el RRC cierre la conexión */
  void (*inactivo)(uint16_t rnti);  /* conectado y sin datos: que se pida su liberación. Se repite si sigue conectado */
  int (*aviso)(const nb_mac_aviso_t *a, int n, uint8_t *pdu, int cabe);   /* Paging-NB con esos módems: sus bytes, o 0 */
  void (*registro)(const char *linea);
} nb_mac_entorno_t;

typedef struct { uint8_t retardo, recurso, mcs, rep, ndi, ack, dci_rep, tono; } nb_mac_dci_t;
enum { NB_MAC_NADA, NB_MAC_MIB, NB_MAC_SIB1, NB_MAC_DCI_N1, NB_MAC_DCI_N0, NB_MAC_DATOS, NB_MAC_DCI_N2 };
typedef struct {
  int que;
  uint16_t rnti;
  int rnti_tipo;
  nb_mac_dci_t dci;       /* con NB_MAC_DATOS, la que los programa */
  int desde_k0, rmax;     /* NPDCCH: subtramas desde el comienzo del espacio de búsqueda; Rmax si no es el del módem */
  int bits;
  const uint8_t *pdu;     /* vale hasta la próxima subtrama */
} nb_mac_bajada_t;
typedef struct { int ack; uint16_t rnti; int bytes; nb_mac_dci_t dci; } nb_mac_subida_t;   /* ack: NPUSCH formato 2 */
enum { NB_MAC_SUBIDAS = 5 };
typedef struct {
  nb_mac_bajada_t bajada;
  int n_subidas;
  nb_mac_subida_t subida[NB_MAC_SUBIDAS];
} nb_mac_orden_t;

void nb_mac_iniciar(const nb_mac_config_t *c, const nb_mac_entorno_t *e);
/* En cada subtrama: abre el turno (hipertramas incluidas; la vuelta se resuelve dentro), lo recibido y las órdenes */
void nb_mac_abrir(uint32_t subtrama);
void nb_mac_preambulo(int indice, int ce, int sfn, int avance);
/* Tras un preámbulo de radio: el módem está con su acceso y no se le pregunta nada durante un rato */
void nb_mac_acceso_en_curso(void);
void nb_mac_ack(uint16_t rnti, int ack);
void nb_mac_bloque(uint16_t rnti, const uint8_t *mac, int n);
const nb_mac_orden_t *nb_mac_cerrar(void);

/* Desde un solo hilo (el de control), y se cumplen en su orden: un mensaje para el módem, y soltarlo cuando lo tenga todo. Lleva el
 * número de conexión que dio msg3: lo de una que ya no existe se ignora. -1 si la cola está llena */
int nb_mac_enviar(uint16_t rnti, uint32_t conexion, const uint8_t *sdu, int n);
int nb_mac_liberar(uint16_t rnti, uint32_t conexion);
/* Desde el mismo: avisar a un módem dormido en su próxima ocasión. -1 si hay demasiados a la espera */
int nb_mac_avisar(const nb_mac_aviso_t *a);

/* Ganchos de prueba sin radio: ¿empieza aquí el espacio común?, ¿se espera un Msg3? */
int nb_mac_toca_comun(void);
int nb_mac_espera_msg3(void);

#ifdef __cplusplus
}
#endif
#endif
