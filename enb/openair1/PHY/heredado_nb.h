/* nextGeNBIot: el receptor NPUSCH heredado de OAI y de Narrowcast-NB, para compararlo con el nuevo (docs/subida.md). Es lo
 * último que queda de su capa física: se retira cuando el nuevo pase la prueba de campo. Solo a 7,68 MS/s. */
#ifndef HEREDADO_NB_H
#define HEREDADO_NB_H
#include <stdint.h>

/* Reserva memoria y calcula tablas; llamar antes que lo demás. Repetirlo no hace nada */
void heredado_iniciar(int pci);
/* Para el banco de subida (nb/sim/banco_subida.cpp), que se carga en lugar de la radio: lo inicia y dice si está listo */
int heredado_listo(void);

/* Los campos de la DCI, salvo en el formato 2: ahí tono es el recurso de ACK. rv, 0 o 2 */
void heredado_empezar(int formato, int msg3, int mcs, int i_ru, int i_rep, int tono, int rv, int rnti, int tbs_bytes);
void heredado_subtrama(const int16_t *iq, int trama, int sf);
/* De la última subtrama: 1 = bloque recibido (o ACK), 2 = NACK, 0 = nada; copia el bloque en bytes */
int heredado_resultado(int formato, uint8_t *bytes, int n);
int heredado_activo(void);

/* La llama el receptor cuando decide; formato 0 datos, 1 ACK */
void heredado_veredicto(int formato, int bien);
#endif
