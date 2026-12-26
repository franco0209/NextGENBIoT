/* nextGeNBIot (2026): mensajes S1AP (TS 36.413) que usa el eNB NB-IoT, entre sus bytes y estas estructuras. Usa los tipos de
 * asn1c, pero recorre los elementos (IE) por su cuenta: uno desconocido no estropea el mensaje. */
#ifndef CODEC_S1AP_H
#define CODEC_S1AP_H
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

enum { S1_MAX_PORTADORES = 11, S1_MAX_REINICIO = 256, S1_MAX_ZONAS = 256, S1_PDU_MAX = 9100 /* un NAS de 8188 bytes y lo suyo */ };

typedef struct { uint8_t b[3]; } s1_plmn_t;
s1_plmn_t s1_plmn(int mcc, int mnc, int cifras_mnc);

typedef struct {                  /* la celda, igual en todos los mensajes */
  s1_plmn_t plmn;
  uint16_t tac;
  uint32_t enb;                   /* macro, 20 bits */
  uint8_t drx;                    /* PagingDRX: 0..3 */
  const char *nombre;             /* o NULL */
} s1_celda_t;

typedef struct { const uint8_t *p; uint32_t n; } s1_nas_t;
typedef struct { uint8_t grupo; int valor; } s1_causa_t;   /* grupo: S1ap_Cause_PR */

typedef struct {
  uint8_t id;
  uint32_t teid;
  uint8_t bits, dir[20];          /* dirección de transporte; bits: su longitud */
  s1_nas_t nas;                   /* solo en lo que llega */
} s1_portador_t;

typedef struct {
  uint32_t enb;
  s1_nas_t nas;
  uint8_t causa;                  /* RRC-Establishment-Cause */
  int hay_tmsi; uint8_t mmec; uint32_t m_tmsi;
  int hay_gummei; s1_plmn_t g_plmn; uint16_t g_grupo; uint8_t g_mmec;
} s1_inicial_t;

typedef struct { uint8_t hay_enb, hay_mme; uint32_t enb, mme; } s1_par_t;

/* Codifican en b (S1_PDU_MAX bytes). Devuelven los bytes, 0 si no se puede */
size_t s1_cod_setup(uint8_t *b, const s1_celda_t *c);
size_t s1_cod_inicial(uint8_t *b, const s1_celda_t *c, const s1_inicial_t *m);
size_t s1_cod_nas(uint8_t *b, const s1_celda_t *c, uint32_t mme, uint32_t enb, s1_nas_t nas);
size_t s1_cod_no_entregado(uint8_t *b, uint32_t mme, uint32_t enb, s1_nas_t nas);
size_t s1_cod_contexto(uint8_t *b, uint32_t mme, uint32_t enb, const s1_portador_t *p, int n);
size_t s1_cod_portadores_no(uint8_t *b, uint32_t mme, uint32_t enb, const uint8_t *ids, int n);   /* ninguno creado */
size_t s1_cod_pide_liberar(uint8_t *b, uint32_t mme, uint32_t enb, int inactivo);      /* user-inactivity o radio-connection-with-ue-lost */
size_t s1_cod_liberado(uint8_t *b, uint32_t mme, uint32_t enb);
size_t s1_cod_reiniciado(uint8_t *b, const s1_par_t *p, int n);
size_t s1_cod_error(uint8_t *b, uint32_t mme, uint32_t enb);                           /* no conozco esa conexión */

typedef enum {
  S1_OTRO,                        /* de un procedimiento que el eNB no atiende: ver procedimiento */
  S1_SETUP_SI, S1_SETUP_NO, S1_NAS, S1_CONTEXTO, S1_PORTADORES, S1_LIBERAR, S1_REINICIO, S1_ERROR,
  S1_AVISO                        /* Paging. Solo con S-TMSI: por el IMSI no se avisa */
} s1_tipo_t;

typedef struct { s1_plmn_t plmn; uint16_t tac; } s1_zona_t;

typedef struct {
  s1_tipo_t tipo;
  int procedimiento;
  s1_par_t id;
  s1_nas_t nas;
  int espera_ms;                  /* S1 Setup Failure: TimeToWait, 0 si no lo trae */
  s1_causa_t causa;
  int n_portadores;
  s1_portador_t portador[S1_MAX_PORTADORES];
  int n_reinicio;                 /* 0: toda la interfaz */
  s1_par_t reinicio[S1_MAX_REINICIO];
  uint16_t indice; uint8_t mmec; uint32_t m_tmsi;              /* aviso: IMSI mod 1024 y S-TMSI del módem */
  int n_zonas;
  s1_zona_t zona[S1_MAX_ZONAS];                                /* y dónde hay que darlo */
  void *asn[S1_MAX_PORTADORES + 1]; int n_asn;                 /* interno */
} s1_mensaje_t;

/* -1 si no se entiende o le falta algo imprescindible. Los NAS apuntan a memoria de m hasta s1_soltar, que hay que llamar siempre */
int s1_descodificar(const uint8_t *b, size_t n, s1_mensaje_t *m);
void s1_soltar(s1_mensaje_t *m);

#ifdef __cplusplus
}
#endif
#endif
