#pragma once

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * The protocols, in Flipper's order (the values are stored in nothing, but
 * applications switch on them). Each one but the base protocols has a parent:
 * MfUltralight and MfClassic run on Iso14443_3a, Iso14443_4a on Iso14443_3a...
 * On the PN532, Iso15693_3, Slix, St25tb are not available at all, and
 * MfPlus, MfDesfire, Ntag4xx, Type4Tag have data types but no poller here:
 * see docs/hardware/nfc.md.
 */
typedef enum {
    NfcProtocolIso14443_3a,
    NfcProtocolIso14443_3b,
    NfcProtocolIso14443_4a,
    NfcProtocolIso14443_4b,
    NfcProtocolIso15693_3,
    NfcProtocolFelica,
    NfcProtocolMfUltralight,
    NfcProtocolMfClassic,
    NfcProtocolMfPlus,
    NfcProtocolMfDesfire,
    NfcProtocolSlix,
    NfcProtocolSt25tb,
    NfcProtocolNtag4xx,
    NfcProtocolType4Tag,
    NfcProtocolNum,
    NfcProtocolInvalid,
} NfcProtocol;

/** NfcProtocolInvalid for a base protocol. */
NfcProtocol nfc_protocol_get_parent(NfcProtocol protocol);

/** Is `parent_protocol` somewhere up the chain of `protocol`? */
bool nfc_protocol_has_parent(NfcProtocol protocol, NfcProtocol parent_protocol);

#ifdef __cplusplus
}
#endif
