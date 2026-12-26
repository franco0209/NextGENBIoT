// Configuración del eNB (docs/configuracion.md): el .conf leído una sola vez y ya comprobado. Interfaz C.
//
// Solo está lo que el eNB usa. Las listas de la norma se guardan como el índice de su valor en el ASN.1
// (nprach_Periodicity = 320 queda como 4); quien las usa comprueba los índices contra las constantes de asn1c.
#ifndef NB_CONFIG_H
#define NB_CONFIG_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#include "nb_ajustes.h"

enum { NB_REG_GLOBAL, NB_REG_HW, NB_REG_PHY, NB_REG_MAC, NB_REG_RLC, NB_REG_PDCP, NB_REG_RRC, NB_REG_GTPU, NB_REG_UDP, NB_REG_OSA,
       NB_REGISTROS };

typedef struct {
  /* Celda */
  uint32_t eNB_ID;
  char eNB_name[64];
  int celda_domestica;                  /* cell_type = CELL_HOME_ENB */
  uint16_t tac, mcc, mnc;
  uint8_t mnc_cifras;
  /* Radio */
  int eutra_band;
  uint32_t downlink_frequency;
  int32_t uplink_frequency_offset;
  int N_RB_DL, Nid_cell;
  int tx_gain, rx_gain;
  int nb_antennas_tx, nb_antennas_rx, nb_antenna_ports;
  int reloj_de_otro;                    /* node_timing = synch_to_other */
  int node_synch_ref;
  /* Red */
  int mmes;                             /* cuántos hay listados; S1AP solo usa el primero */
  char mme_ipv4[16], mme_ipv6[46];
  int mme_usa_ipv4, mme_usa_ipv6;
  uint16_t sctp_entrada, sctp_salida;
  uint32_t ip_s1_mme, ip_s1u;           /* en el orden de la red; la segunda solo se le dice al MME, no llega nada por ella */
  int drx_s1;                           /* ciclo de paging que anuncia el S1 Setup: índice de rf32, rf64, rf128, rf256 */
  /* RLC de bajada: PDU y bytes (0, sin límite) y veces */
  struct {
    int poll_pdu, poll_byte, max_retx_threshold;
  } srb1;
  /* SIB1 y SIB2: índices, salvo donde se dice */
  struct {
    int rach_raResponseWindowSize, rach_macContentionResolutionTimer, rach_powerRampingStep;
    int rach_preambleInitialReceivedTargetPower, rach_preambleTransMax_CE;
    int bcch_modificationPeriodCoeff, pcch_defaultPagingCycle;
    int nprach_CP_Length, nprach_Periodicity, nprach_StartTime, nprach_SubcarrierOffset, nprach_NumSubcarriers;
    int nprach_SubcarrierMSG3_RangeStart, maxNumPreambleAttemptCE;
    int npdcch_NumRepetitions_RA, npdcch_StartSF_CSS_RA, npdcch_Offset_RA;
    int npdsch_nrs_Power;               /* valor */
    int npusch_ack_nack_numRepetitions;
    int npusch_threeTone_CyclicShift, npusch_sixTone_CyclicShift;
    int npusch_groupHoppingEnabled;     /* 0 o 1 */
    int npusch_groupAssignment;         /* valor */
    int npusch_p0_Nominal, npusch_alpha, deltaPreambleMsg3; /* p0 y deltaPreambleMsg3, valor */
    int t300, t301, t310, t311, n310, n311;
  } sib;
  /* Registro: nivel 0 (emerg) a 9 (trace), y detalle en los bits de nb/registro */
  int nivel[NB_REGISTROS], detalle[NB_REGISTROS];
  int claves_sin_efecto;                /* de LTE o de funciones quitadas: se aceptan y no hacen nada */
} nb_config_t;

/* Leen el .conf de un archivo o de un texto. Devuelven 0 si vale; si no, -1 y en error una frase que dice qué clave
 * corregir. aj debe traer los valores por defecto: la sección NB_IoT_ajustes cambia los que nombre. */
int nb_config_leer(const char *archivo, nb_config_t *c, nb_ajustes_t *aj, char *error, size_t cabe);
int nb_config_leer_texto(const char *texto, nb_config_t *c, nb_ajustes_t *aj, char *error, size_t cabe);

/* La configuración vigente: la fija el arranque, antes de crear los hilos, y después solo se lee. */
extern nb_config_t nb_config_vigente;
static inline const nb_config_t *nb_config(void) { return &nb_config_vigente; }

#ifdef __cplusplus
}
#endif
#endif
