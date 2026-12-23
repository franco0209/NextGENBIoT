/* nextGeNBIot, núcleo propio: MAC de NB-IoT para el código en C del eNB. De momento, solo cuánto dura cada concesión de
 * subida (docs/mac.md). Un solo hilo, el de radio. */
#ifndef NB_MAC_H
#define NB_MAC_H
#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
  int mcs, i_ru;      /* los campos de la DCI N0 */
  int n_ru, tbs;      /* unidades de recurso de 8 ms y bits */
} nb_mac_concesion_t;

/* Un bloque de datos que ha llegado (o no) y la SNR por tono con que lo ha medido el receptor */
void nb_mac_subida_medida(float snr_db, int recibido);
/* Se ha ido el módem: lo medido ya no vale */
void nb_mac_subida_olvidar(void);
/* La concesión para esos bytes (se cuentan 125 como mucho): la más corta que aguanta la señal medida, o la de siempre, la
 * más robusta, si no se ha medido */
nb_mac_concesion_t nb_mac_subida_concesion(int bytes);

#ifdef __cplusplus
}
#endif
#endif
