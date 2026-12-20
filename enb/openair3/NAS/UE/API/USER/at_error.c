/*
 * Licensed to the OpenAirInterface (OAI) Software Alliance under one or more
 * contributor license agreements.  See the NOTICE file distributed with
 * this work for additional information regarding copyright ownership.
 * The OpenAirInterface Software Alliance licenses this file to You under
 * the OAI Public License, Version 1.0  (the "License"); you may not use this file
 * except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *      http://www.openairinterface.org/?page_id=698
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 *-------------------------------------------------------------------------------
 * For more information about the OpenAirInterface (OAI) Software Alliance:
 *      contact@openairinterface.org
 */

/*****************************************************************************

Source    at_error.c

Version   0.1

Date    2012/03/12

Product   NAS stack

Subsystem Application Programming Interface

Author    Frederic Maurel

Description Defines error codes returned when execution of AT command
    failed.

*****************************************************************************/

#include "at_error.h"
#include "commonDef.h"
#include "nas_log.h"

#include <string.h> // strcpy
#include <stdio.h>  // sprintf

/****************************************************************************/
/****************  E X T E R N A L    D E F I N I T I O N S  ****************/
/****************************************************************************/

// FIXME put this in .h
extern int at_response_format_v1;

/*
 * Result code suppression indicator (set by ATQ0 and ATQ1)
 * -------------------------------------------------------
 *  FALSE - Result codes are transmitted to the user application
 *  TRUE  - Result codes are suppressed and not transmitted
 */
int at_error_code_suppression_q1 = FALSE;

/*
 * Verbose mode indicator (set by ATV0, ATV1 and AT+CMEE)
 * ------------------------------------------------------
 */
at_error_format_t at_error_format = AT_ERROR_OFF;

/****************************************************************************/
/*******************  L O C A L    D E F I N I T I O N S  *******************/
/****************************************************************************/

/*
 * General errors
 * --------------
 */
static const char * _at_error_str[] = {
  "phone failure",
  "no connection to phone",
  "phone-adaptor link reserved",
  "operation not allowed",
  "operation not supported",
  "PH-SIM PIN required",
  "PH-FSIM PIN required",
  "PH-FSIM PUK required",
  NULL,
  NULL,
  "SIM not inserted",
  "SIM PIN required",
  "SIM PUK required",
  "SIM failure",
  "SIM busy",
  "SIM wrong",
  "incorrect password",
  "SIM PIN2 required",
  "SIM PUK2 required",
  NULL,
  "memory full",
  "invalid index",
  "not found",
  "memory failure",
  "text string too long",
  "invalid characters in text string",
  "dial string too long",
  "invalid characters in dial string",
  NULL,
  NULL,
  "no network service",
  "network timeout",
  "network not allowed - emergency calls only",
  NULL,
  NULL,
  NULL,
  NULL,
  NULL,
  NULL,
  NULL,
  "network personalization PIN required",
  "network personalization PUK required",
  "network subset personalization PIN required",
  "network subset personalization PUK required",
  "service provider personalization PIN required",
  "service provider personalization PUK required",
  "corporate personalization PIN required",
  "corporate personalization PUK required",
  "hidden key required",
  "EAP method not supported",
  "Incorrect parameters",
};

/*
 * GPRS-related errors
 * -------------------
 */
static const char* _at_error_gprs[] = {
  "Illegal MS",
  NULL,
  NULL,
  "Illegal ME",
  "GPRS services not allowed",
  NULL,
  NULL,
  NULL,
  "PLMN not allowed",
  "Location area not allowed",
  "Roaming not allowed in this location area",
  NULL,
  NULL,
  NULL,
  NULL,
  NULL,
  NULL,
  NULL,
  NULL,
  NULL,
  NULL,
  NULL,
  NULL,
  NULL,
  NULL,
  NULL,
  NULL,
  NULL,
  NULL,
  "service option not supported",
  "requested service option not subscribed",
  "service option temporarily out of order",
  NULL,
  NULL,
  NULL,
  NULL,
  NULL,
  NULL,
  NULL,
  NULL,
  NULL,
  NULL,
  NULL,
  NULL,
  NULL,
  "unspecified GPRS error",
  "PDP authentication failure",
  "invalid mobile class",
  "Last PDN disconnection not allowed",
};

/*
 * VBS / VGCS and eMLPP -related errors
 * ------------------------------------
 */
static const char* _at_error_vbs[] = {
  /* 151 "VBS/VGCS not supported by the network" */
  "No service subscription on SIM",
  "No subscription for group ID",
  "Group Id not activated on SIM",
  "No matching notification",
  "VBS/VGCS call already present",
  "Congestion",
  "Network failure",
  "Uplink busy",
  "No access rights for SIM file",
  "No subscription for priority",
  "operation not applicable or not possible",
  "Group Id prefixes not supported",
  "Group Id prefixes not usable for VBS",
  "Group Id prefix value invalid",
};

/* Returns the verbose value of AT command error */
static const char* _at_error_to_string(int error);

static int _at_error_encode_ok(char* buffer);
static int _at_error_encode_ko(char* buffer, at_error_type_t type, int error);

/****************************************************************************/
/******************  E X P O R T E D    F U N C T I O N S  ******************/
/****************************************************************************/

/****************************************************************************
 **                                                                        **
 ** Name:  at_error_set_format()                                     **
 **                                                                        **
 ** Description: Sets the format of the error code                         **
 **                                                                        **
 ** Inputs:  format:  Format of the error code                   **
 **      Others:  None                                       **
 **                                                                        **
 ** Outputs:   Return:  None                                       **
 **      Others:  at_error_format                            **
 **                                                                        **
 ***************************************************************************/
void at_error_set_format(at_error_format_t format)
{
  LOG_FUNC_IN;

  at_error_format = format;

  LOG_FUNC_OUT;
}

/****************************************************************************
 **                                                                        **
 ** Name:  at_error_get_format()                                     **
 **                                                                        **
 ** Description: Gets the format of the error code                         **
 **                                                                        **
 ** Inputs:  format:  Format of the error code                   **
 **      Others:  None                                       **
 **                                                                        **
 ** Outputs:   Return:  None                                       **
 **      Others:  at_error_format                            **
 **                                                                        **
 ***************************************************************************/
at_error_format_t at_error_get_format(void)
{
  LOG_FUNC_IN;

  LOG_FUNC_RETURN (at_error_format);
}


/****************************************************************************/
/*********************  L O C A L    F U N C T I O N S  *********************/
/****************************************************************************/

