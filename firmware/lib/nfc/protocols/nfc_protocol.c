#include "nfc_protocol.h"

static const NfcProtocol nfc_protocol_parents[NfcProtocolNum] = {
    [NfcProtocolIso14443_3a] = NfcProtocolInvalid,
    [NfcProtocolIso14443_3b] = NfcProtocolInvalid,
    [NfcProtocolIso14443_4a] = NfcProtocolIso14443_3a,
    [NfcProtocolIso14443_4b] = NfcProtocolIso14443_3b,
    [NfcProtocolIso15693_3] = NfcProtocolInvalid,
    [NfcProtocolFelica] = NfcProtocolInvalid,
    [NfcProtocolMfUltralight] = NfcProtocolIso14443_3a,
    [NfcProtocolMfClassic] = NfcProtocolIso14443_3a,
    [NfcProtocolMfPlus] = NfcProtocolIso14443_4a,
    [NfcProtocolMfDesfire] = NfcProtocolIso14443_4a,
    [NfcProtocolSlix] = NfcProtocolIso15693_3,
    [NfcProtocolSt25tb] = NfcProtocolInvalid,
    [NfcProtocolNtag4xx] = NfcProtocolIso14443_4a,
    [NfcProtocolType4Tag] = NfcProtocolIso14443_4a,
};

NfcProtocol nfc_protocol_get_parent(NfcProtocol protocol) {
    return protocol < NfcProtocolNum ? nfc_protocol_parents[protocol] : NfcProtocolInvalid;
}

bool nfc_protocol_has_parent(NfcProtocol protocol, NfcProtocol parent_protocol) {
    NfcProtocol parent = nfc_protocol_get_parent(protocol);
    while(parent != NfcProtocolInvalid) {
        if(parent == parent_protocol) return true;
        parent = nfc_protocol_get_parent(parent);
    }
    return false;
}
