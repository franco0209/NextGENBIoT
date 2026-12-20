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
Source      nas_parser.c

Version     0.1

Date        2012/02/27

Product     NAS stack

Subsystem   NAS main process

Author      Frederic Maurel

Description NAS command line parser

*****************************************************************************/

#include "nas_parser.h"
#include "parser.h"

#include <stdio.h>  // fprintf
#include <stdlib.h> // atoi

/****************************************************************************/
/****************  E X T E R N A L    D E F I N I T I O N S  ****************/
/****************************************************************************/

/****************************************************************************/
/*******************  L O C A L    D E F I N I T I O N S  *******************/
/****************************************************************************/

/*
 * Identifiers of the NAS command line options
 */
enum {
  NAS_PARSER_UE_ID,           /* User Equipement Identifier   */
  NAS_PARSER_TRACE_LEVEL,     /* Logging trace level      */
  NAS_PARSER_USER_HOST,       /* User app layer's hostname    */
  NAS_PARSER_NETWORK_HOST,        /* Network layer's hostname */
  NAS_PARSER_USER_PORT,       /* User app layer's port number */
  NAS_PARSER_NETWORK_PORT,        /* Network layer's port number  */
  NAS_PARSER_DEVICE_PATH,     /* Device pathname      */
  NAS_PARSER_DEVICE_ATTR,     /* Device attribute parameters  */
  NAS_PARSER_NB_OPTIONS
};

/* -----------------------------------------------------
 * Definition of the internal NAS command line structure
 * -----------------------------------------------------
 *  The command line is defined with a name (default is "NASprocess"
 *  but it will be replaced by the command name actually used at
 *  runtime), a number of options and the list of options.
 *  An option is defined with a name, an argument following the name,
 *  the usage displayed by the usage function and a default value.
 */
static parser_command_line_t nasParserCommandLine = {
  "NASprocess",           /* Command name         */
  NAS_PARSER_NB_OPTIONS,      /* Number of options        */
  {                 /* Command line options     */
    {
      "-ueid", "<ueid>", "UE identifier\t\t\t",
      NAS_PARSER_DEFAULT_UE_ID
    },
    {
      "-trace", "<mask>", "Logging trace level\t\t",
      NAS_PARSER_DEFAULT_TRACE_LEVEL
    },
    {
      "-uhost", "<uhost>", "User app layer's hostname\t",
      NAS_PARSER_DEFAULT_USER_HOSTNAME
    },
    {
      "-nhost", "<nhost>", "Network layer's hostname\t",
      NAS_PARSER_DEFAULT_NETWORK_HOSTNAME
    },
    {
      "-uport", "<uport>", "User app layer's port number\t",
      NAS_PARSER_DEFAULT_USER_PORT_NUMBER
    },
    {
      "-nport", "<nport>", "Network layer's port number\t",
      NAS_PARSER_DEFAULT_NETWORK_PORT_NUMBER
    },
    {"-dev", "<devpath>", "Device pathname\t\t", "NULL"},
    {"-params", "<params>", "Device attribute parameters", "NULL"},
  }
};

/*
 * Converts a string, containing hexadecimal formatted integer, to an integer
 */
static int atohex(const char *a_char);

/****************************************************************************/
/******************  E X P O R T E D    F U N C T I O N S  ******************/
/****************************************************************************/

/****************************************************************************/
/*********************  L O C A L    F U N C T I O N S  *********************/
/****************************************************************************/

