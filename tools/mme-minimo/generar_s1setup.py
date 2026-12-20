#!/usr/bin/env python3
"""Genera el S1 Setup Response fijo de tools/mme-minimo/mme_minimo.py (requiere pycrate).

PLMN 999/70 (la de campo), grupo de MME 1, código de MME 1. Uso: generar_s1setup.py  -> imprime el PDU en hex.
"""
from pycrate_asn1dir import S1AP

PLMN_999_70 = bytes.fromhex("99f907")  # TBCD: MCC 999, MNC 70 (dos dígitos, relleno F)
pdu = S1AP.S1AP_PDU_Descriptions.S1AP_PDU
pdu.set_val(("successfulOutcome", {
    "procedureCode": 17,  # S1Setup
    "criticality": "reject",
    "value": ("S1SetupResponse", {"protocolIEs": [
        {"id": 61, "criticality": "ignore", "value": ("MMEname", "nextgenbiot-oraculo")},
        {"id": 105, "criticality": "reject", "value": ("ServedGUMMEIs", [
            {"servedPLMNs": [PLMN_999_70], "servedGroupIDs": [b"\x00\x01"], "servedMMECs": [b"\x01"]}])},
        {"id": 87, "criticality": "ignore", "value": ("RelativeMMECapacity", 255)},
    ]}),
}))
print(pdu.to_aper().hex())
