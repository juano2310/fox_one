#pragma once

#include <nfc/protocols/nfc_generic_event.h>
#include <nfc/protocols/nfc_device_base.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * A poller: it drives the reader for one protocol (MfClassic, MfUltralight,
 * Iso14443_4a...) on a worker thread and calls back with the protocol's
 * events. Build it with the protocol you expect; parent protocols are set up
 * automatically (a MfClassic poller runs on an Iso14443_3a one).
 *
 * The callback runs on the worker thread. It returns an NfcCommand (Continue,
 * Stop...) and, for the events that ask for data (a key, a mode), fills the
 * event's data in place.
 */
typedef struct NfcPoller NfcPoller;

typedef struct {
    NfcGenericInstance* poller;
    NfcGenericEventData* parent_event_data;
} NfcGenericEventEx;

typedef NfcCommand (*NfcGenericCallbackEx)(NfcGenericEventEx event, void* context);

NfcPoller* nfc_poller_alloc(Nfc* nfc, NfcProtocol protocol);
void nfc_poller_free(NfcPoller* instance);

void nfc_poller_start(NfcPoller* instance, NfcGenericCallback callback, void* context);
/** Like start, but the callback also receives the parent poller's raw event. */
void nfc_poller_start_ex(NfcPoller* instance, NfcGenericCallbackEx callback, void* context);
void nfc_poller_stop(NfcPoller* instance);

/** Blocking: true as soon as a card of the protocol is in the field. */
bool nfc_poller_detect(NfcPoller* instance);

NfcProtocol nfc_poller_get_protocol(const NfcPoller* instance);
/** The protocol data the poller has gathered (cast to the protocol's type). */
const NfcDeviceData* nfc_poller_get_data(const NfcPoller* instance);

#ifdef __cplusplus
}
#endif
