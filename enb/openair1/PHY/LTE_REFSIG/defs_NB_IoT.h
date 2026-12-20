/* Modificado para nextGeNBIot (2026-12): NRS en nb/phy/dl */
/*******************************************************************************

 *******************************************************************************/
/*! \file PHY/LTE_REFSIG/defs_NB_IoT.c
* \function called by lte_dl_cell_spec_NB_IoT.c ,	 TS 36-211, V13.4.0 2017-02
* \author M. KANJ
* \date 2017
* \version 0.0
* \company bcom
* \email: matthieu.kanj@b-com.com
* \note
* \warning
*/

/* Definitions for NB_IoT Reference signals */

#ifndef __LTE_REFSIG_DEFS_NB_IOT__H__
#define __LTE_REFSIG_DEFS_NB_IOT__H__

#include "PHY/defs_NB_IoT.h"
#include "PHY/defs.h"
/** @ingroup _PHY_REF_SIG
 * @{
*/
unsigned int lte_gold_generic_NB_IoT(unsigned int *x1, unsigned int *x2, unsigned char reset);

unsigned int lte_gold_generic_NB_IoT(unsigned int  *x1,
									 unsigned int  *x2,
									 unsigned char reset);
		
void generate_ul_ref_sigs_rx_NB_IoT(void);

void free_ul_ref_sigs_NB_IoT(void);
			 
#endif
