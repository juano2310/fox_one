#pragma once

#include "iso14443_3a_poller.h"
#include <nfc/nfc_i.h>
#include <nfc/protocols/nfc_generic_event.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    Iso14443_3aPollerStateIdle,
    Iso14443_3aPollerStateActivated,
} Iso14443_3aPollerState;

struct Iso14443_3aPoller {
    Nfc* nfc;
    Iso14443_3aPollerState state;
    Iso14443_3aData data;

    NfcGenericCallback callback;
    void* context;

    Iso14443_3aPollerEvent iso14443_3a_event;
    Iso14443_3aPollerEventData iso14443_3a_event_data;
    NfcGenericEvent general_event;
};

Nfc* iso14443_3a_poller_get_nfc(Iso14443_3aPoller* instance);

#ifdef __cplusplus
}
#endif
