/* nextGeNBIot: el equipo de radio y el hilo que lo atiende. */
#ifndef RADIO_NB_H
#define RADIO_NB_H

extern volatile int oai_exit;    /* el programa termina */

/* Abre el controlador (liboai_device.so) y prepara la celda. Si no puede, termina el programa */
void radio_nb_abrir(int reloj_externo);
void radio_nb_lanzar(void);      /* crea el hilo; espera a radio_nb_empezar */
void radio_nb_empezar(void);     /* el S1 Setup ha acabado: la celda sale al aire */
void radio_nb_cerrar(void);      /* para el equipo; repetirlo no hace nada */
void radio_nb_esperar(void);     /* a que acabe el hilo */

void exit_fun(const char *motivo);
#endif
