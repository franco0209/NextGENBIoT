/* nextGeNBIot: el equipo de radio y el hilo que lo atiende. */
#ifndef RADIO_NB_H
#define RADIO_NB_H

extern volatile int oai_exit;    /* el programa termina */

/* Abre el controlador (liboai_device.so) y prepara la celda. Si no puede, termina el programa */
void radio_nb_abrir(int reloj_externo);
void radio_nb_lanzar(void);      /* crea el hilo; espera a radio_nb_empezar */
void radio_nb_empezar(void);     /* ya hay MME: la celda sale al aire */
/* Con oai_exit puesto: espera al hilo y cierra el equipo. Si la radio había fallado, dice por qué; si no, NULL */
const char *radio_nb_cerrar(void);
#endif
