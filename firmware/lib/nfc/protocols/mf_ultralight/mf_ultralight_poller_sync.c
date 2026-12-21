#include "mf_ultralight_poller_sync.h"

#include <nfc/nfc_poller.h>
#include <nfc/nfc_platform.h>

#include <furi.h>
#include <string.h>

typedef enum {
    MfuSyncOpReadCard,
    MfuSyncOpReadPage,
    MfuSyncOpWritePage,
    MfuSyncOpReadVersion,
    MfuSyncOpReadSignature,
    MfuSyncOpReadCounter,
    MfuSyncOpReadTearing,
} MfuSyncOp;

typedef struct {
    MfuSyncOp op;
    uint16_t page;
    uint8_t index;
    MfUltralightError error;
    volatile bool done;
    const MfUltralightPollerAuthContext* auth;
    MfUltralightData* card;
    void* out;
} MfuSyncCtx;

static NfcCommand mfu_sync_item_callback(NfcGenericEventEx event, void* context) {
    MfuSyncCtx* ctx = context;
    MfUltralightPoller* poller = event.poller;
    const Iso14443_3aPollerEvent* iso3a_event = event.parent_event_data;
    if(iso3a_event->type != Iso14443_3aPollerEventTypeReady) return NfcCommandContinue;

    switch(ctx->op) {
    case MfuSyncOpReadPage: {
        MfUltralightPageReadCommandData data;
        ctx->error = mf_ultralight_poller_read_page(poller, (uint8_t)ctx->page, &data);
        if(ctx->error == MfUltralightErrorNone) memcpy(ctx->out, data.page[0].data, 4);
        break;
    }
    case MfuSyncOpWritePage:
        ctx->error = mf_ultralight_poller_write_page(poller, (uint8_t)ctx->page, ctx->out);
        break;
    case MfuSyncOpReadVersion:
        ctx->error = mf_ultralight_poller_read_version(poller, ctx->out);
        break;
    case MfuSyncOpReadSignature:
        ctx->error = mf_ultralight_poller_read_signature(poller, ctx->out);
        break;
    case MfuSyncOpReadCounter:
        ctx->error = mf_ultralight_poller_read_counter(poller, ctx->index, ctx->out);
        break;
    case MfuSyncOpReadTearing:
        ctx->error = mf_ultralight_poller_read_tearing_flag(poller, ctx->index, ctx->out);
        break;
    default:
        break;
    }
    ctx->done = true;
    return NfcCommandStop;
}

static MfUltralightError mfu_sync_run_item(Nfc* nfc, MfuSyncCtx* ctx) {
    NfcPoller* poller = nfc_poller_alloc(nfc, NfcProtocolMfUltralight);
    if(!poller) return MfUltralightErrorProtocol;
    ctx->error = MfUltralightErrorTimeout;
    ctx->done = false;
    nfc_poller_start_ex(poller, mfu_sync_item_callback, ctx);
    const NfcPlatform* platform = nfc_platform_get();
    while(!ctx->done) {
        platform->delay_ms(10);
    }
    nfc_poller_stop(poller);
    nfc_poller_free(poller);
    return ctx->error;
}

MfUltralightError mf_ultralight_poller_sync_read_page(Nfc* nfc, uint16_t page, MfUltralightPage* data) {
    MfuSyncCtx ctx = {.op = MfuSyncOpReadPage, .page = page, .out = data};
    return mfu_sync_run_item(nfc, &ctx);
}

MfUltralightError mf_ultralight_poller_sync_write_page(Nfc* nfc, uint16_t page, MfUltralightPage* data) {
    MfuSyncCtx ctx = {.op = MfuSyncOpWritePage, .page = page, .out = data};
    return mfu_sync_run_item(nfc, &ctx);
}

MfUltralightError mf_ultralight_poller_sync_read_version(Nfc* nfc, MfUltralightVersion* data) {
    MfuSyncCtx ctx = {.op = MfuSyncOpReadVersion, .out = data};
    return mfu_sync_run_item(nfc, &ctx);
}

MfUltralightError mf_ultralight_poller_sync_read_signature(Nfc* nfc, MfUltralightSignature* data) {
    MfuSyncCtx ctx = {.op = MfuSyncOpReadSignature, .out = data};
    return mfu_sync_run_item(nfc, &ctx);
}

MfUltralightError mf_ultralight_poller_sync_read_counter(Nfc* nfc, uint8_t counter_num, MfUltralightCounter* data) {
    MfuSyncCtx ctx = {.op = MfuSyncOpReadCounter, .index = counter_num, .out = data};
    return mfu_sync_run_item(nfc, &ctx);
}

MfUltralightError
    mf_ultralight_poller_sync_read_tearing_flag(Nfc* nfc, uint8_t flag_num, MfUltralightTearingFlag* data) {
    MfuSyncCtx ctx = {.op = MfuSyncOpReadTearing, .index = flag_num, .out = data};
    return mfu_sync_run_item(nfc, &ctx);
}

/* ---- read_card ---- */

typedef struct {
    MfUltralightData* data;
    const MfUltralightPollerAuthContext* auth;
    MfUltralightError error;
    volatile bool done;
} MfuSyncCardCtx;

static NfcCommand mfu_sync_card_callback(NfcGenericEvent event, void* context) {
    MfuSyncCardCtx* ctx = context;
    MfUltralightPoller* poller = event.instance;
    const MfUltralightPollerEvent* mfu_event = event.event_data;

    if(mfu_event->type == MfUltralightPollerEventTypeAuthRequest) {
        if(ctx->auth) {
            mfu_event->data->auth_context.password = ctx->auth->password;
            mfu_event->data->auth_context.skip_auth = ctx->auth->skip_auth;
        } else {
            mfu_event->data->auth_context.skip_auth = true;
        }
        return NfcCommandContinue;
    }
    if(mfu_event->type == MfUltralightPollerEventTypeReadSuccess) {
        mf_ultralight_copy(ctx->data, mf_ultralight_poller_get_data(poller));
        ctx->error = MfUltralightErrorNone;
        ctx->done = true;
        return NfcCommandStop;
    }
    if(mfu_event->type == MfUltralightPollerEventTypeReadFailed) {
        ctx->error = mfu_event->data->error;
        ctx->done = true;
        return NfcCommandStop;
    }
    return NfcCommandContinue;
}

MfUltralightError mf_ultralight_poller_sync_read_card(
    Nfc* nfc,
    MfUltralightData* data,
    const MfUltralightPollerAuthContext* auth_context) {
    NfcPoller* poller = nfc_poller_alloc(nfc, NfcProtocolMfUltralight);
    if(!poller) return MfUltralightErrorProtocol;
    MfuSyncCardCtx ctx = {.data = data, .auth = auth_context, .error = MfUltralightErrorTimeout, .done = false};
    nfc_poller_start(poller, mfu_sync_card_callback, &ctx);
    const NfcPlatform* platform = nfc_platform_get();
    while(!ctx.done) {
        platform->delay_ms(10);
    }
    nfc_poller_stop(poller);
    nfc_poller_free(poller);
    return ctx.error;
}
