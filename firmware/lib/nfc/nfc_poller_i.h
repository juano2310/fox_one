#pragma once

#include "nfc_poller.h"
#include "nfc_i.h"

#ifdef __cplusplus
extern "C" {
#endif

/* The vtable a protocol poller registers (internal). A poller is a node in a
 * chain: its alloc receives the parent poller instance (the Nfc* for a base
 * protocol), and its run is called by the parent with the parent's event. */

typedef NfcGenericInstance* (*NfcPollerAlloc)(void* prev);
typedef void (*NfcPollerFree)(NfcGenericInstance* instance);
typedef void (*NfcPollerSetCallback)(NfcGenericInstance* instance, NfcGenericCallback callback, void* context);
typedef NfcCommand (*NfcPollerRun)(NfcGenericEvent event, void* context);
typedef bool (*NfcPollerDetect)(NfcGenericEvent event, void* context);
typedef const NfcDeviceData* (*NfcPollerGetData)(const NfcGenericInstance* instance);

typedef struct {
    NfcProtocol protocol;
    NfcPollerAlloc alloc;
    NfcPollerFree free;
    NfcPollerSetCallback set_callback;
    NfcPollerRun run;
    NfcPollerDetect detect;
    NfcPollerGetData get_data;
} NfcPollerBase;

/** The registered poller for `protocol`, or NULL if the PN532 has none. */
const NfcPollerBase* nfc_poller_get_base(NfcProtocol protocol);

extern const NfcPollerBase nfc_poller_iso14443_3a;
extern const NfcPollerBase nfc_poller_iso14443_4a;
extern const NfcPollerBase nfc_poller_iso14443_3b;
extern const NfcPollerBase nfc_poller_iso14443_4b;
extern const NfcPollerBase nfc_poller_mf_ultralight;
extern const NfcPollerBase nfc_poller_mf_classic;
extern const NfcPollerBase nfc_poller_felica;

#ifdef __cplusplus
}
#endif
