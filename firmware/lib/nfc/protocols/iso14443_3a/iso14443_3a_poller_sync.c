#include "iso14443_3a_poller_sync.h"
#include "iso14443_3a_poller.h"

#include <nfc/nfc_poller.h>
#include <nfc/nfc_platform.h>

#include <furi.h>

typedef struct {
    Iso14443_3aData* data;
    Iso14443_3aError error;
    volatile bool done;
} Iso14443_3aSyncCtx;

static NfcCommand iso14443_3a_sync_callback(NfcGenericEvent event, void* context) {
    Iso14443_3aSyncCtx* ctx = context;
    Iso14443_3aPoller* poller = event.instance;
    const Iso14443_3aPollerEvent* iso_event = event.event_data;

    if(iso_event->type == Iso14443_3aPollerEventTypeReady) {
        iso14443_3a_copy(ctx->data, iso14443_3a_poller_get_data(poller));
        ctx->error = Iso14443_3aErrorNone;
        ctx->done = true;
        return NfcCommandStop;
    } else if(iso_event->type == Iso14443_3aPollerEventTypeError) {
        ctx->error = iso_event->data->error;
        ctx->done = true;
        return NfcCommandStop;
    }
    return NfcCommandContinue;
}

Iso14443_3aError iso14443_3a_poller_sync_read(Nfc* nfc, Iso14443_3aData* data) {
    NfcPoller* poller = nfc_poller_alloc(nfc, NfcProtocolIso14443_3a);
    if(!poller) return Iso14443_3aErrorNotPresent;
    Iso14443_3aSyncCtx ctx = {.data = data, .error = Iso14443_3aErrorTimeout, .done = false};
    nfc_poller_start(poller, iso14443_3a_sync_callback, &ctx);
    const NfcPlatform* platform = nfc_platform_get();
    while(!ctx.done) {
        platform->delay_ms(10);
    }
    nfc_poller_stop(poller);
    nfc_poller_free(poller);
    return ctx.error;
}
