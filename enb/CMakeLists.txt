# nextGeNBIot E2: construcción mínima del eNB NB-IoT. Sustituye a cmake_targets/CMakeLists.txt y a build_oai.
# GENERADO por tools/e2_generar_cmake.py a partir de la compilación de referencia de 8bb4c94 (build_oai --eNB -x
# -w USRP): mismas fuentes, macros, opciones, orden de cabeceras y enlace. Comprobado objeto por objeto con
# tools/e2_comparar_objetos.py. Para cambiar la construcción, editar este archivo (ya no hace falta regenerarlo).
#
# Uso, desde un directorio de compilación (el de referencia es cmake_targets/lte_build_oai/build):
#   cmake -DCMAKE_BUILD_TYPE=RelWithDebInfo <enb> && make lte-softmodem oai_usrpdevif
# Requiere asn1c de Eurecom (224dc1f), castxml, python3 (o python), libconfig, libssl, nettle, libsctp, libxml2,
# libforms (xforms) y UHD.
cmake_minimum_required(VERSION 3.5)
project(nextgenbiot_enb C CXX)

set(OAI ${CMAKE_CURRENT_SOURCE_DIR})
set(GEN ${CMAKE_BINARY_DIR}/CMakeFiles)   # mismo lugar que OAI: no cambian las rutas de lo generado
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE RelWithDebInfo)
endif()
find_package(PythonInterp REQUIRED)

# ---------------------------------------------------------------- opciones (idénticas a la referencia)
# Cada función en su sección: el enlazador descarta lo que lte-softmodem no alcanza (--gc-sections, más abajo).
set(CMAKE_C_FLAGS "-mavx2 -msse4.1 -mssse3 -std=gnu99 -Wall -Wstrict-prototypes -fno-strict-aliasing -funroll-loops -Wno-packed-bitfield-compat -fPIC -mavx2 -msse4.1 -mssse3 -std=gnu99 -Wall -Wstrict-prototypes -fno-strict-aliasing -funroll-loops -Wno-packed-bitfield-compat -fPIC -ffunction-sections -fdata-sections")
set(CMAKE_C_FLAGS_RELWITHDEBINFO "-g -O2")
# Opciones extra para compiladores nuevos (E3), p. ej. -DNB_C_EXTRA=-fcommon con gcc >= 10. Vacío = como la referencia.
set(NB_C_EXTRA "" CACHE STRING "opciones C extra")
if(NB_C_EXTRA)
  set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} ${NB_C_EXTRA}")
endif()
# El controlador del USRP: c++11 con UHD 3.15 (cadena de 16.04); UHD 4.x exige c++17 (-DNB_CXX_STD=c++17).
set(NB_CXX_STD "c++11" CACHE STRING "norma de C++ del controlador del USRP")
set(CMAKE_CXX_FLAGS "-mavx2 -msse4.1 -mssse3 -std=${NB_CXX_STD}")
set(CMAKE_CXX_FLAGS_RELWITHDEBINFO "-O2 -g")
set(NB_DEFINICIONES
  "ASN1_MINIMUM_VERSION=924"
  "CMAKER"
  "CMAKE_BUILD_TYPE=\"RelWithDebInfo\""
  "DRIVER2013"
  "ENABLE_FXP"
  "ENABLE_ITTI"
  "ENABLE_NAS_UE_LOGGING"
  "ENABLE_SECURITY"
  "ENABLE_USE_CPU_EXECUTION_TIME"
  "ENABLE_USE_MME"
  "ENABLE_VCD"
  "ENB_MODE"
  "EXMIMO_IOT"
  "FIRMWARE_VERSION=\"No svn information\""
  "JUMBO_FRAME"
  "LINK_ENB_PDCP_TO_GTPV1U"
  "LOG_NO_THREAD"
  "MAC_CONTEXT"
  "MAX_NUM_CCs=1"
  "NAS_BUILT_IN_UE"
  "NAS_UE"
  "NB_ANTENNAS_RX=2"
  "NB_ANTENNAS_TX=4"
  "NB_ANTENNAS_TXRX=2"
  "NB_IOT"
  "NB_IOT_CRC_REVOVERY"
  "NETTLE_VERSION_MAJOR=3"
  "NETTLE_VERSION_MINOR=2"
  "NEW_FFT"
  "NO_RRM"
  "None=1"
  "OAI_NW_DRIVER_USE_NETLINK"
  "OAI_USRP=1"
  "OPENAIR1"
  "OPENAIR2"
  "OPENAIR_LTE"
  "PACKAGE_BUGREPORT=\"openair4g-devel@lists.eurecom.fr\""
  "PACKAGE_NAME=\"lte-softmodem\""
  "PACKAGE_VERSION=\"Branch:  Abrev. Hash:  Date: \""
  "PC_DSP"
  "PC_TARGET"
  "PHYSIM"
  "PHY_CONTEXT"
  "PUCCH"
  "Rel14=1"
  "S1AP_VERSION=R10"
  "TRACE_RLC_AM_PDU"
  "TRACE_RLC_MUTEX"
  "USER_MODE"
  "X2AP_VERSION=R11"
  "XFORMS"
  "STDC_HEADERS=1"
  "HAVE_SYS_TYPES_H=1"
  "HAVE_SYS_STAT_H=1"
  "HAVE_STDLIB_H=1"
  "HAVE_STRING_H=1"
  "HAVE_MEMORY_H=1"
  "HAVE_STRINGS_H=1"
  "HAVE_INTTYPES_H=1"
  "HAVE_STDINT_H=1"
  "HAVE_UNISTD_H=1"
  "HAVE_FCNTL_H=1"
  "HAVE_ARPA_INET_H=1"
  "HAVE_SYS_TIME_H=1"
  "HAVE_SYS_SOCKET_H=1"
  "HAVE_STRERROR=1"
  "HAVE_SOCKET=1"
  "HAVE_MEMSET=1"
  "HAVE_GETTIMEOFDAY=1"
  "HAVE_MALLOC=1"
  "HAVE_LIBSCTP"
  "MALLOC_CHECK_=3"
  "UPDATE_RELEASE_9"
  "UPDATE_RELEASE_10"
)
set(NB_CABECERAS
  ${GEN}/Rel14
  ${GEN}/R10.5
  ${OAI}/openair3/S1AP
  ${OAI}/targets/ARCH/USRP/USERSPACE/LIB
  ${OAI}/targets/ARCH/ETHERNET/USERSPACE/LIB
  ${OAI}/targets/ARCH/COMMON
  ${GEN}
  ${OAI}/openair2/COMMON
  ${OAI}/openair2/UTIL
  ${OAI}/openair2/UTIL/LOG
  ${OAI}/openair3/COMMON
  ${OAI}/openair3/UTILS
  ${OAI}/openair1
  ${OAI}/openair2
  ${OAI}/openair2/LAYER2/RLC
  ${OAI}/openair2/LAYER2/RLC/AM_v9.3.0
  ${OAI}/openair2/LAYER2/RLC/UM_v9.3.0
  ${OAI}/openair2/LAYER2/RLC/TM_v9.3.0
  ${OAI}/openair2/LAYER2/PDCP_v10.1.0
  ${OAI}/openair2/RRC/LITE/MESSAGES
  ${OAI}/openair2/RRC/LITE
  ${OAI}/common/utils
  ${OAI}/common/utils/itti
  ${OAI}/openair3/NAS/COMMON
  ${OAI}/openair3/NAS/COMMON/API/NETWORK
  ${OAI}/openair3/NAS/COMMON/EMM/MSG
  ${OAI}/openair3/NAS/COMMON/ESM/MSG
  ${OAI}/openair3/NAS/COMMON/IES
  ${OAI}/openair3/NAS/COMMON/UTIL
  ${OAI}/openair3/SECU
  ${OAI}/openair3/SCTP
  ${OAI}/openair3/UDP
  ${OAI}/openair3/GTPV1-U
  ${OAI}/targets/COMMON
  ${OAI}/openair2/ENB_APP
  ${OAI}/openair2/ENB_APP/CONTROL_MODULES/MAC
  ${OAI}/openair2/UTIL/OSA
  ${OAI}/openair2/UTIL/LFDS/liblfds6.1.1/liblfds611/inc
  ${OAI}/openair2/UTIL/LFDS/liblfds7.0.0/liblfds700/inc
  ${OAI}/openair2/UTIL/MEM
  ${OAI}/openair2/UTIL/LISTS
  ${OAI}/openair2/UTIL/FIFO
  ${OAI}/openair2/UTIL/OCG
  ${OAI}/openair2/UTIL/MATH
  ${OAI}/openair2/UTIL/OMG
  ${OAI}/openair2/UTIL/OTG
  ${OAI}/openair2/UTIL/CLI
  ${OAI}/openair2/UTIL/OPT
  ${OAI}/openair2/UTIL/OMV
  ${OAI}/openair3/GTPV1-U/nw-gtpv1u/shared
  ${OAI}/openair3/GTPV1-U/nw-gtpv1u/include
  /opt/oai
  ${OAI}/common/utils/hashtable
  ${OAI}/common/utils/msc
  ${OAI}/openair3/NAS/UE
  ${OAI}/openair3/NAS/UE/API/USER
  ${OAI}/openair3/NAS/UE/API/USIM
  ${OAI}/openair3/NAS/UE/EMM
  ${OAI}/openair3/NAS/UE/EMM/SAP
  ${OAI}/openair3/NAS/UE/ESM
  ${OAI}/openair3/NAS/UE/ESM/SAP
  ${OAI}/openair2/UTIL/LFDS/liblfds6.1.1/liblfds611/src
  ${OAI}/openair2/UTIL/LFDS/liblfds7.0.0/liblfds700/src
  /usr/include/libxml2
  /usr/include/pgm-5.2
  /usr/lib/x86_64-linux-gnu/pgm-5.2/include
  /usr/include/atlas
  /usr/include/X11
  ${OAI}/common/utils/T
)

# ---------------------------------------------------------------- ASN.1 generado (mismos scripts que OAI)
set(GEN_ASN1 ${OAI}/cmake_targets/tools/generate_asn1)
set(FIX_ASN1 ${CMAKE_COMMAND} -E env OPENAIR_DIR=${OAI} ${OAI}/cmake_targets/tools/fix_asn1)
set(RRC_GRAMATICA ${OAI}/openair2/RRC/LITE/MESSAGES/asn1c/ASN1_files/RRC-e30.asn)
set(RRC_DIR ${GEN}/Rel14)
set(S1AP_ASN ${OAI}/openair3/S1AP/MESSAGES/ASN1/R10.5)
set(S1AP_DIR ${GEN}/R10.5)
function(nb_ejecutar)
  execute_process(COMMAND ${ARGN} RESULT_VARIABLE r)
  if(NOT r EQUAL 0)
    message(FATAL_ERROR "falló: ${ARGN}")
  endif()
endfunction()
nb_ejecutar(${GEN_ASN1} ${RRC_DIR} ${RRC_GRAMATICA})
nb_ejecutar(${FIX_ASN1} ${RRC_DIR} RRC Rel14)
nb_ejecutar(${GEN_ASN1} ${S1AP_DIR} ${S1AP_ASN}/S1AP-CommonDataTypes.asn ${S1AP_ASN}/S1AP-Constants.asn
                         ${S1AP_ASN}/S1AP-IEs.asn ${S1AP_ASN}/S1AP-PDU.asn)
nb_ejecutar(${PYTHON_EXECUTABLE} ${OAI}/openair3/S1AP/MESSAGES/ASN1/asn1tostruct.py
            -f${S1AP_ASN}/S1AP-PDU-Contents.asn -o${S1AP_DIR})
nb_ejecutar(${FIX_ASN1} ${S1AP_DIR} S1AP R10)
file(GLOB RRC_GENERADO ${RRC_DIR}/*.c)
file(GLOB S1AP_GENERADO ${S1AP_DIR}/*.c)

# messages_xml.h: descripción de los mensajes ITTI para su volcado de depuración (castxml, como en OAI).
set(ITTI_OPCIONES "-std=gnu89")
foreach(d ${NB_DEFINICIONES})
  list(APPEND ITTI_OPCIONES "-D${d}")
endforeach()
foreach(d ${NB_CABECERAS})
  list(APPEND ITTI_OPCIONES "-I${d}")
endforeach()
find_program(GCCXML gccxml)
if(GCCXML)
  set(XML_ORDEN ${GCCXML} ${ITTI_OPCIONES} -fxml=${GEN}/messages.xml ${OAI}/common/utils/itti/intertask_interface_types.h)
else()
  set(XML_ORDEN castxml --castxml-gccxml ${ITTI_OPCIONES} ${OAI}/common/utils/itti/intertask_interface_types.h
      -o ${GEN}/messages.xml)
endif()
add_custom_command(OUTPUT ${GEN}/messages.xml COMMAND ${XML_ORDEN}
  DEPENDS ${S1AP_DIR}/s1ap_ies_defs.h ${RRC_DIR}/asn1_constants.h)
add_custom_command(OUTPUT ${GEN}/messages_xml.h
  COMMAND sed -e 's/ *//' -e 's/\"/\\\\\"/g' -e 's/^/\"/' -e 's/$$/\\\\n\"/' ${GEN}/messages.xml > ${GEN}/messages_xml.h
  DEPENDS ${GEN}/messages.xml)

# ---------------------------------------------------------------- núcleo propio en C++20 (nb/, junto a enb/)
# Necesita gcc >= 10: en la cadena de 16.04 no se compila y el eNB se queda con el código heredado.
# -ffast-math solo aquí y solo al compilar: al enlazar cambiaría el redondeo de todo el eNB.
if(CMAKE_CXX_COMPILER_VERSION VERSION_GREATER 10)
  set(NB_NUCLEO ON)
  list(APPEND NB_DEFINICIONES NB_NUCLEO)
  list(APPEND NB_CABECERAS ${OAI}/../nb/phy/ul)
  add_library(nb_phy STATIC ${OAI}/../nb/phy/ul/nb_ul.cpp)
  set_target_properties(nb_phy PROPERTIES COMPILE_FLAGS
    "-std=c++20 -O3 -march=haswell -ffast-math -fPIC -fvisibility=hidden -Wall -Wextra")
  set(NB_NUCLEO_LIBS nb_phy stdc++)
endif()

# ---------------------------------------------------------------- bibliotecas
function(nb_biblioteca nombre)
  add_library(${nombre} STATIC ${ARGN})
  target_compile_definitions(${nombre} PRIVATE ${NB_DEFINICIONES})
  target_include_directories(${nombre} PRIVATE ${NB_CABECERAS})
endfunction()

nb_biblioteca(RRC_LIB
  ${RRC_GENERADO}
  ${OAI}/openair2/RRC/LITE/MESSAGES/asn1_msg.c
  ${OAI}/openair2/RRC/LITE/MESSAGES/asn1_msg_NB_IoT.c
)
nb_biblioteca(S1AP_LIB
  ${S1AP_GENERADO}
  ${OAI}/openair3/S1AP/s1ap_common.c
)
nb_biblioteca(S1AP_ENB
  ${OAI}/openair3/S1AP/s1ap_eNB.c
  ${OAI}/openair3/S1AP/s1ap_eNB_context_management_procedures.c
  ${OAI}/openair3/S1AP/s1ap_eNB_decoder.c
  ${OAI}/openair3/S1AP/s1ap_eNB_encoder.c
  ${OAI}/openair3/S1AP/s1ap_eNB_handlers.c
  ${OAI}/openair3/S1AP/s1ap_eNB_itti_messaging.c
  ${OAI}/openair3/S1AP/s1ap_eNB_management_procedures.c
  ${OAI}/openair3/S1AP/s1ap_eNB_nas_procedures.c
  ${OAI}/openair3/S1AP/s1ap_eNB_nnsf.c
  ${OAI}/openair3/S1AP/s1ap_eNB_trace.c
  ${OAI}/openair3/S1AP/s1ap_eNB_ue_context.c
)
nb_biblioteca(GTPV1U
  ${OAI}/openair2/RRC/LITE/rrc_eNB_GTPV1U.c
  ${OAI}/openair3/GTPV1-U/nw-gtpv1u/src/NwGtpv1uTunnelEndPoint.c
  ${OAI}/openair3/GTPV1-U/nw-gtpv1u/src/NwGtpv1uTrxn.c
  ${OAI}/openair3/GTPV1-U/nw-gtpv1u/src/NwGtpv1uMsg.c
  ${OAI}/openair3/GTPV1-U/nw-gtpv1u/src/NwGtpv1u.c
  ${OAI}/openair3/GTPV1-U/gtpv1u_teid_pool.c
)
nb_biblioteca(SECU_OSA
  ${OAI}/openair2/UTIL/OSA/osa_key_deriver.c
  ${OAI}/openair2/UTIL/OSA/osa_rijndael.c
  ${OAI}/openair2/UTIL/OSA/osa_snow3g.c
  ${OAI}/openair2/UTIL/OSA/osa_stream_eea.c
  ${OAI}/openair2/UTIL/OSA/osa_stream_eia.c
)
nb_biblioteca(UTIL
  ${OAI}/common/utils/nb_ajustes.c
  ${OAI}/openair2/UTIL/LISTS/list.c
  ${OAI}/openair2/UTIL/LISTS/list2.c
  ${OAI}/openair2/UTIL/LOG/log.c
  ${OAI}/openair2/UTIL/LOG/vcd_signal_dumper.c
  ${OAI}/openair2/UTIL/MATH/oml.c
  ${OAI}/openair2/UTIL/MEM/mem_block.c
  ${OAI}/openair2/UTIL/OPT/probe.c
  ${OAI}/openair2/UTIL/OTG/otg_tx.c
  ${OAI}/openair2/UTIL/OTG/otg.c
  ${OAI}/openair2/UTIL/OTG/otg_models.c
)
nb_biblioteca(HASHTABLE
  ${OAI}/common/utils/hashtable/hashtable.c
)
nb_biblioteca(SCTP_CLIENT
  ${OAI}/openair3/SCTP/sctp_common.c
  ${OAI}/openair3/SCTP/sctp_eNB_task.c
  ${OAI}/openair3/SCTP/sctp_eNB_itti_messaging.c
)
nb_biblioteca(UDP
  ${OAI}/openair3/UDP/udp_eNB_task.c
)
nb_biblioteca(SCHED_LIB
  ${OAI}/openair1/SCHED/phy_procedures_lte_eNb.c
  ${OAI}/openair1/SCHED/phy_procedures_lte_eNb_NB_IoT.c
  ${OAI}/openair1/SCHED/phy_procedures_lte_ue.c
  ${OAI}/openair1/SCHED/phy_procedures_lte_common.c
  ${OAI}/openair1/SCHED/phy_procedures_lte_common_NB_IoT.c
  ${OAI}/openair1/SCHED/IF_Module_L1_primitives_NB_IoT.c
)
nb_biblioteca(PHY
  ${OAI}/openair1/PHY/LTE_TRANSPORT/npss_NB_IoT.c
  ${OAI}/openair1/PHY/LTE_TRANSPORT/nsss_NB_IoT.c
  ${OAI}/openair1/PHY/LTE_TRANSPORT/pilots_NB_IoT.c
  ${OAI}/openair1/PHY/LTE_TRANSPORT/dlsch_coding.c
  ${OAI}/openair1/PHY/LTE_TRANSPORT/dlsch_coding_NB_IoT.c
  ${OAI}/openair1/PHY/LTE_TRANSPORT/dlsch_modulation.c
  ${OAI}/openair1/PHY/LTE_TRANSPORT/dlsch_modulation_NB_IoT.c
  ${OAI}/openair1/PHY/LTE_TRANSPORT/dlsch_demodulation.c
  ${OAI}/openair1/PHY/LTE_TRANSPORT/dlsch_scrambling.c
  ${OAI}/openair1/PHY/LTE_TRANSPORT/dlsch_scrambling_NB_IoT.c
  ${OAI}/openair1/PHY/LTE_TRANSPORT/dci_tools.c
  ${OAI}/openair1/PHY/LTE_TRANSPORT/dci_tools_NB_IoT.c
  ${OAI}/openair1/PHY/LTE_TRANSPORT/uci_tools.c
  ${OAI}/openair1/PHY/LTE_TRANSPORT/lte_mcs.c
  ${OAI}/openair1/PHY/LTE_TRANSPORT/lte_mcs_NB_IoT.c
  ${OAI}/openair1/PHY/LTE_TRANSPORT/lte_Isc_NB_IoT.c
  ${OAI}/openair1/PHY/LTE_TRANSPORT/npbch_NB_IoT.c
  ${OAI}/openair1/PHY/LTE_TRANSPORT/SIB_NB_IoT.c
  ${OAI}/openair1/PHY/LTE_TRANSPORT/dci_NB_IoT.c
  ${OAI}/openair1/PHY/LTE_TRANSPORT/phich.c
  ${OAI}/openair1/PHY/LTE_TRANSPORT/pcfich.c
  ${OAI}/openair1/PHY/LTE_TRANSPORT/pucch.c
  ${OAI}/openair1/PHY/LTE_TRANSPORT/prach.c
  ${OAI}/openair1/PHY/LTE_TRANSPORT/nprach_NB_IoT.c
  ${OAI}/openair1/PHY/LTE_TRANSPORT/pmch.c
  ${OAI}/openair1/PHY/LTE_TRANSPORT/pch.c
  ${OAI}/openair1/PHY/LTE_TRANSPORT/group_hopping.c
  ${OAI}/openair1/PHY/LTE_TRANSPORT/ulsch_demodulation_NB_IoT.c
  ${OAI}/openair1/PHY/LTE_TRANSPORT/ulsch_decoding.c
  ${OAI}/openair1/PHY/LTE_TRANSPORT/ulsch_decoding_NB_IoT.c
  ${OAI}/openair1/PHY/LTE_TRANSPORT/print_stats.c
  ${OAI}/openair1/PHY/LTE_TRANSPORT/if4_tools.c
  ${OAI}/openair1/PHY/LTE_TRANSPORT/if5_tools.c
  ${OAI}/openair1/PHY/MODULATION/ofdm_mod.c
  ${OAI}/openair1/PHY/MODULATION/slot_fep_ul.c
  ${OAI}/openair1/PHY/MODULATION/ul_7_5_kHz.c
  ${OAI}/openair1/PHY/MODULATION/beamforming.c
  ${OAI}/openair1/PHY/LTE_ESTIMATION/lte_sync_time.c
  ${OAI}/openair1/PHY/LTE_ESTIMATION/lte_ul_channel_estimation_NB_IoT.c
  ${OAI}/openair1/PHY/LTE_REFSIG/lte_dl_cell_spec_NB_IoT.c
  ${OAI}/openair1/PHY/LTE_REFSIG/lte_gold.c
  ${OAI}/openair1/PHY/LTE_REFSIG/lte_gold_NB_IoT.c
  ${OAI}/openair1/PHY/LTE_REFSIG/lte_gold_mbsfn.c
  ${OAI}/openair1/PHY/LTE_REFSIG/lte_ul_ref.c
  ${OAI}/openair1/PHY/LTE_REFSIG/lte_ul_ref_NB_IoT.c
  ${OAI}/openair1/PHY/CODING/lte_segmentation.c
  ${OAI}/openair1/PHY/CODING/lte_segmentation_NB_IoT.c
  ${OAI}/openair1/PHY/CODING/ccoding_byte.c
  ${OAI}/openair1/PHY/CODING/ccoding_byte_NB_IoT.c
  ${OAI}/openair1/PHY/CODING/ccoding_byte_lte.c
  ${OAI}/openair1/PHY/CODING/3gpplte_sse.c
  ${OAI}/openair1/PHY/CODING/crc_byte.c
  ${OAI}/openair1/PHY/CODING/crc_byte_NB_IoT.c
  ${OAI}/openair1/PHY/CODING/3gpplte_turbo_decoder_sse_8bit.c
  ${OAI}/openair1/PHY/CODING/3gpplte_turbo_decoder_sse_16bit.c
  ${OAI}/openair1/PHY/CODING/3gpplte_turbo_decoder_avx2_16bit.c
  ${OAI}/openair1/PHY/CODING/lte_rate_matching.c
  ${OAI}/openair1/PHY/CODING/lte_rate_matching_NB_IoT.c
  ${OAI}/openair1/PHY/CODING/viterbi.c
  ${OAI}/openair1/PHY/CODING/viterbi_lte.c
  ${OAI}/openair1/PHY/INIT/lte_init.c
  ${OAI}/openair1/PHY/INIT/lte_init_NB_IoT.c
  ${OAI}/openair1/PHY/INIT/lte_parms.c
  ${OAI}/openair1/PHY/TOOLS/lte_dfts.c
  ${OAI}/openair1/PHY/TOOLS/cmult_vv.c
  ${OAI}/openair1/PHY/TOOLS/cdot_prod.c
  ${OAI}/openair1/PHY/TOOLS/dB_routines.c
  ${OAI}/openair1/PHY/TOOLS/time_meas.c
)
nb_biblioteca(LFDS
  ${OAI}/openair2/UTIL/LFDS/liblfds6.1.1/liblfds611/src/lfds611_queue/lfds611_queue_queue.c
  ${OAI}/openair2/UTIL/LFDS/liblfds6.1.1/liblfds611/src/lfds611_queue/lfds611_queue_delete.c
  ${OAI}/openair2/UTIL/LFDS/liblfds6.1.1/liblfds611/src/lfds611_queue/lfds611_queue_new.c
  ${OAI}/openair2/UTIL/LFDS/liblfds6.1.1/liblfds611/src/lfds611_ringbuffer/lfds611_ringbuffer_new.c
  ${OAI}/openair2/UTIL/LFDS/liblfds6.1.1/liblfds611/src/lfds611_ringbuffer/lfds611_ringbuffer_delete.c
  ${OAI}/openair2/UTIL/LFDS/liblfds6.1.1/liblfds611/src/lfds611_ringbuffer/lfds611_ringbuffer_get_and_put.c
  ${OAI}/openair2/UTIL/LFDS/liblfds6.1.1/liblfds611/src/lfds611_freelist/lfds611_freelist_new.c
  ${OAI}/openair2/UTIL/LFDS/liblfds6.1.1/liblfds611/src/lfds611_freelist/lfds611_freelist_get_and_set.c
  ${OAI}/openair2/UTIL/LFDS/liblfds6.1.1/liblfds611/src/lfds611_freelist/lfds611_freelist_pop_push.c
  ${OAI}/openair2/UTIL/LFDS/liblfds6.1.1/liblfds611/src/lfds611_freelist/lfds611_freelist_delete.c
  ${OAI}/openair2/UTIL/LFDS/liblfds6.1.1/liblfds611/src/lfds611_liblfds/lfds611_liblfds_aligned_free.c
  ${OAI}/openair2/UTIL/LFDS/liblfds6.1.1/liblfds611/src/lfds611_liblfds/lfds611_liblfds_aligned_malloc.c
  ${OAI}/openair2/UTIL/LFDS/liblfds6.1.1/liblfds611/src/lfds611_abstraction/lfds611_abstraction_free.c
  ${OAI}/openair2/UTIL/LFDS/liblfds6.1.1/liblfds611/src/lfds611_abstraction/lfds611_abstraction_malloc.c
)
nb_biblioteca(L2
  ${OAI}/openair2/PHY_INTERFACE/IF_Module_NB_IoT.c
  ${OAI}/openair2/PHY_INTERFACE/IF_Module_L2_primitives_NB_IoT.c
  ${OAI}/openair2/LAYER2/openair2_proc.c
  ${OAI}/openair2/LAYER2/PDCP_v10.1.0/pdcp.c
  ${OAI}/openair2/LAYER2/PDCP_v10.1.0/pdcp_fifo.c
  ${OAI}/openair2/LAYER2/PDCP_v10.1.0/pdcp_sequence_manager.c
  ${OAI}/openair2/LAYER2/PDCP_v10.1.0/pdcp_primitives.c
  ${OAI}/openair2/LAYER2/PDCP_v10.1.0/pdcp_security.c
  ${OAI}/openair2/LAYER2/RLC/AM_v9.3.0/rlc_am.c
  ${OAI}/openair2/LAYER2/RLC/AM_v9.3.0/rlc_am_init.c
  ${OAI}/openair2/LAYER2/RLC/AM_v9.3.0/rlc_am_timer_poll_retransmit.c
  ${OAI}/openair2/LAYER2/RLC/AM_v9.3.0/rlc_am_timer_reordering.c
  ${OAI}/openair2/LAYER2/RLC/AM_v9.3.0/rlc_am_timer_status_prohibit.c
  ${OAI}/openair2/LAYER2/RLC/AM_v9.3.0/rlc_am_segment.c
  ${OAI}/openair2/LAYER2/RLC/AM_v9.3.0/rlc_am_in_sdu.c
  ${OAI}/openair2/LAYER2/RLC/AM_v9.3.0/rlc_am_receiver.c
  ${OAI}/openair2/LAYER2/RLC/AM_v9.3.0/rlc_am_retransmit.c
  ${OAI}/openair2/LAYER2/RLC/AM_v9.3.0/rlc_am_rx_list.c
  ${OAI}/openair2/LAYER2/RLC/AM_v9.3.0/rlc_am_reassembly.c
  ${OAI}/openair2/LAYER2/RLC/AM_v9.3.0/rlc_am_status_report.c
  ${OAI}/openair2/LAYER2/RLC/TM_v9.3.0/rlc_tm.c
  ${OAI}/openair2/LAYER2/RLC/TM_v9.3.0/rlc_tm_init.c
  ${OAI}/openair2/LAYER2/RLC/UM_v9.3.0/rlc_um.c
  ${OAI}/openair2/LAYER2/RLC/UM_v9.3.0/rlc_um_fsm.c
  ${OAI}/openair2/LAYER2/RLC/UM_v9.3.0/rlc_um_control_primitives.c
  ${OAI}/openair2/LAYER2/RLC/UM_v9.3.0/rlc_um_segment.c
  ${OAI}/openair2/LAYER2/RLC/UM_v9.3.0/rlc_um_reassembly.c
  ${OAI}/openair2/LAYER2/RLC/UM_v9.3.0/rlc_um_receiver.c
  ${OAI}/openair2/LAYER2/RLC/UM_v9.3.0/rlc_um_dar.c
  ${OAI}/openair2/LAYER2/RLC/rlc_mac.c
  ${OAI}/openair2/LAYER2/RLC/rlc.c
  ${OAI}/openair2/LAYER2/RLC/rlc_rrc.c
  ${OAI}/openair2/RRC/LITE/rrc_UE.c
  ${OAI}/openair2/RRC/LITE/rrc_eNB.c
  ${OAI}/openair2/RRC/LITE/rrc_eNB_S1AP.c
  ${OAI}/openair2/RRC/LITE/rrc_eNB_UE_context.c
  ${OAI}/openair2/RRC/LITE/rrc_common.c
  ${OAI}/openair2/RRC/LITE/L2_interface.c
  ${OAI}/openair2/RRC/LITE/L2_interface_NB_IoT.c
  ${OAI}/openair2/LAYER2/MAC/main.c
  ${OAI}/openair2/LAYER2/MAC/main_NB_IoT.c
  ${OAI}/openair2/LAYER2/MAC/ue_procedures.c
  ${OAI}/openair2/LAYER2/MAC/eNB_scheduler_NB_IoT.c
  ${OAI}/openair2/LAYER2/MAC/eNB_scheduler_dlsch_NB_IoT.c
  ${OAI}/openair2/LAYER2/MAC/eNB_scheduler_ulsch_NB_IoT.c
  ${OAI}/openair2/LAYER2/MAC/eNB_scheduler_bch_NB_IoT.c
  ${OAI}/openair2/LAYER2/MAC/eNB_scheduler_primitives.c
  ${OAI}/openair2/LAYER2/MAC/output_handler_NB_IoT.c
  ${OAI}/openair2/LAYER2/MAC/eNB_scheduler_RA_NB_IoT.c
  ${OAI}/openair2/LAYER2/MAC/config.c
  ${OAI}/openair2/LAYER2/MAC/config_NB_IoT.c
  ${OAI}/openair2/LAYER2/MAC/schedule_tool_NB_IoT.c
  ${OAI}/openair2/ENB_APP/enb_app.c
  ${OAI}/openair2/ENB_APP/enb_config.c
)
nb_biblioteca(LIB_NAS_UE
  ${OAI}/openair3/NAS/COMMON/EMM/MSG/SecurityModeCommand.c
  ${OAI}/openair3/NAS/COMMON/EMM/MSG/SecurityModeComplete.c
)
nb_biblioteca(ITTI
  ${OAI}/common/utils/itti/intertask_interface.c
  ${OAI}/common/utils/itti/intertask_interface_dump.c
  ${OAI}/common/utils/itti/backtrace.c
  ${OAI}/common/utils/itti/signals.c
  ${OAI}/common/utils/itti/timer.c
)
set_source_files_properties(${RRC_GENERADO} ${OAI}/openair2/RRC/LITE/MESSAGES/asn1_msg.c
  ${OAI}/openair2/RRC/LITE/MESSAGES/asn1_msg_NB_IoT.c PROPERTIES COMPILE_FLAGS -w)  # como OAI

# ---------------------------------------------------------------- lte-softmodem
add_executable(lte-softmodem ${GEN}/messages_xml.h
  ${OAI}/targets/RT/USER/rt_wrapper.c
  ${OAI}/targets/RT/USER/lte-enb.c
  ${OAI}/targets/RT/USER/lte-softmodem.c
  ${OAI}/openair1/SIMULATION/TOOLS/taus.c
  ${OAI}/targets/SIMU/USER/init_lte.c
  ${OAI}/targets/COMMON/create_tasks.c
  ${OAI}/targets/ARCH/COMMON/common_lib.c
  ${OAI}/common/utils/system.c
  ${OAI}/openair3/GTPV1-U/gtpv1u_eNB.c
  ${OAI}/openair1/PHY/TOOLS/lte_phy_scope.c
  ${OAI}/targets/RT/USER/stats.c
)
target_compile_definitions(lte-softmodem PRIVATE ${NB_DEFINICIONES})
target_include_directories(lte-softmodem PRIVATE ${NB_CABECERAS})
set_target_properties(lte-softmodem PROPERTIES LINK_FLAGS "-Wl,-rpath -Wl,${CMAKE_BINARY_DIR} -L/usr/lib64/atlas -Wl,--gc-sections -Wl,--dynamic-list=${OAI}/exportados.txt -Wl,-Map=${CMAKE_BINARY_DIR}/mapa.txt -ldl")
# El binario busca liboai_device.so (dlopen) junto a sí mismo: así funciona fuera del directorio de compilación.
# BUILD_RPATH existe desde CMake 3.8; en la cadena de 16.04 (3.5) se ignora y queda la ruta de compilación.
set_target_properties(lte-softmodem PROPERTIES BUILD_RPATH "$ORIGIN")
target_link_libraries(lte-softmodem
  -Wl,--start-group RRC_LIB S1AP_LIB S1AP_ENB GTPV1U SECU_OSA UTIL HASHTABLE SCTP_CLIENT UDP SCHED_LIB PHY LFDS L2 LIB_NAS_UE ITTI ${NB_NUCLEO_LIBS} -Wl,--end-group
  -lxml2 -lpthread -lm -lconfig -lrt -lcrypt -lcrypto -lssl -lcrypto -lnettle -lsctp -lforms -ldl -lssl -lnettle -lsctp -lforms -ldl -Wl,-rpath,/usr/lib64/atlas)

# ---------------------------------------------------------------- controlador del USRP (dlopen liboai_device.so)
add_library(oai_usrpdevif MODULE ${OAI}/targets/ARCH/USRP/USERSPACE/LIB/usrp_lib.cpp)
target_compile_definitions(oai_usrpdevif PRIVATE
  "ASN1_MINIMUM_VERSION=924"
  "CMAKER"
  "CMAKE_BUILD_TYPE=\"RelWithDebInfo\""
  "DRIVER2013"
  "ENABLE_FXP"
  "ENABLE_ITTI"
  "ENABLE_NAS_UE_LOGGING"
  "ENABLE_SECURITY"
  "ENABLE_USE_CPU_EXECUTION_TIME"
  "ENABLE_USE_MME"
  "ENABLE_VCD"
  "ENB_MODE"
  "EXMIMO_IOT"
  "FIRMWARE_VERSION=\"No svn information\""
  "JUMBO_FRAME"
  "LINK_ENB_PDCP_TO_GTPV1U"
  "LOG_NO_THREAD"
  "MAC_CONTEXT"
  "MAX_NUM_CCs=1"
  "NAS_BUILT_IN_UE"
  "NAS_UE"
  "NB_ANTENNAS_RX=2"
  "NB_ANTENNAS_TX=4"
  "NB_ANTENNAS_TXRX=2"
  "NB_IOT"
  "NB_IOT_CRC_REVOVERY"
  "NETTLE_VERSION_MAJOR=3"
  "NETTLE_VERSION_MINOR=2"
  "NEW_FFT"
  "NO_RRM"
  "None=1"
  "OAI_NW_DRIVER_USE_NETLINK"
  "OAI_USRP=1"
  "OPENAIR1"
  "OPENAIR2"
  "OPENAIR_LTE"
  "PACKAGE_BUGREPORT=\"openair4g-devel@lists.eurecom.fr\""
  "PACKAGE_NAME=\"lte-softmodem\""
  "PACKAGE_VERSION=\"Branch:  Abrev. Hash:  Date: \""
  "PC_DSP"
  "PC_TARGET"
  "PHYSIM"
  "PHY_CONTEXT"
  "PUCCH"
  "Rel14=1"
  "S1AP_VERSION=R10"
  "TRACE_RLC_AM_PDU"
  "TRACE_RLC_MUTEX"
  "USER_MODE"
  "X2AP_VERSION=R11"
  "XFORMS"
  "NDEBUG"
  "UPDATE_RELEASE_9"
  "UPDATE_RELEASE_10"
)
target_include_directories(oai_usrpdevif PRIVATE ${NB_CABECERAS})
target_link_libraries(oai_usrpdevif uhd)
set_target_properties(oai_usrpdevif PROPERTIES PREFIX lib)

# ---------------------------------------------------------------- pruebas sin radio del fork
add_executable(narrowcast_sib1 EXCLUDE_FROM_ALL ${OAI}/tests/narrowcast/sib1.c ${OAI}/common/utils/nb_ajustes.c
  ${OAI}/openair2/RRC/LITE/MESSAGES/asn1_msg_NB_IoT.c)
target_compile_definitions(narrowcast_sib1 PRIVATE ${NB_DEFINICIONES})
target_include_directories(narrowcast_sib1 PRIVATE ${NB_CABECERAS})
set_target_properties(narrowcast_sib1 PROPERTIES COMPILE_FLAGS "-UNDEBUG -ffunction-sections -fdata-sections"
  LINK_FLAGS "-Wl,--no-export-dynamic,--gc-sections")
target_link_libraries(narrowcast_sib1 RRC_LIB m)
