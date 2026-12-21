#pragma once

#include "nfc_protocol.h"
#include <nfc/nfc.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef void NfcGenericInstance;
typedef void NfcGenericEventData;

/**
 * What a poller or listener reports: `instance` is the protocol's poller
 * (e.g. MfClassicPoller*) for the protocol's own calls, `event_data` its event
 * (e.g. const MfClassicPollerEvent*).
 */
typedef struct {
    NfcProtocol protocol;
    NfcGenericInstance* instance;
    NfcGenericEventData* event_data;
} NfcGenericEvent;

typedef NfcCommand (*NfcGenericCallback)(NfcGenericEvent event, void* context);

#ifdef __cplusplus
}
#endif
