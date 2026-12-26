#include "mf_classic_poller_sync.h"

#include <nfc/nfc_poller.h>
#include <nfc/nfc_platform.h>

#include <furi.h>
#include <string.h>

typedef enum {
    MfcSyncOpAuth,
    MfcSyncOpReadBlock,
    MfcSyncOpWriteBlock,
    MfcSyncOpDetectType,
} MfcSyncOp;

typedef struct {
    MfcSyncOp op;
    uint8_t block_num;
    MfClassicKey* key;
    MfClassicKeyType key_type;
    void* out;
    MfClassicType type;
    MfClassicError error;
    volatile bool done;
} MfcSyncCtx;

static NfcCommand mfc_sync_item_callback(NfcGenericEventEx event, void* context) {
    MfcSyncCtx* ctx = context;
    MfClassicPoller* poller = event.poller;
    const Iso14443_3aPollerEvent* iso3a_event = event.parent_event_data;
    if(iso3a_event->type != Iso14443_3aPollerEventTypeReady) return NfcCommandContinue;

    switch(ctx->op) {
    case MfcSyncOpAuth:
        ctx->error = mf_classic_poller_auth(poller, ctx->block_num, ctx->key, ctx->key_type, ctx->out, false);
        break;
    case MfcSyncOpReadBlock:
        ctx->error = mf_classic_poller_auth(poller, ctx->block_num, ctx->key, ctx->key_type, NULL, false);
        if(ctx->error == MfClassicErrorNone) {
            ctx->error = mf_classic_poller_read_block(poller, ctx->block_num, ctx->out);
        }
        break;
    case MfcSyncOpWriteBlock:
        ctx->error = mf_classic_poller_auth(poller, ctx->block_num, ctx->key, ctx->key_type, NULL, false);
        if(ctx->error == MfClassicErrorNone) {
            ctx->error = mf_classic_poller_write_block(poller, ctx->block_num, ctx->out);
        }
        break;
    case MfcSyncOpDetectType: {
        const MfClassicData* data = mf_classic_poller_get_data(poller);
        ctx->type = data->type;
        ctx->error = MfClassicErrorNone;
        break;
    }
    }
    mf_classic_poller_halt(poller);
    ctx->done = true;
    return NfcCommandStop;
}

static MfClassicError mfc_sync_run(Nfc* nfc, MfcSyncCtx* ctx) {
    NfcPoller* poller = nfc_poller_alloc(nfc, NfcProtocolMfClassic);
    if(!poller) return MfClassicErrorProtocol;
    ctx->error = MfClassicErrorTimeout;
    ctx->done = false;
    nfc_poller_start_ex(poller, mfc_sync_item_callback, ctx);
    const NfcPlatform* platform = nfc_platform_get();
    while(!ctx->done) {
        platform->delay_ms(10);
    }
    nfc_poller_stop(poller);
    nfc_poller_free(poller);
    return ctx->error;
}

MfClassicError mf_classic_poller_sync_auth(
    Nfc* nfc,
    uint8_t block_num,
    MfClassicKey* key,
    MfClassicKeyType key_type,
    MfClassicAuthContext* data) {
    MfcSyncCtx ctx = {.op = MfcSyncOpAuth, .block_num = block_num, .key = key, .key_type = key_type, .out = data};
    return mfc_sync_run(nfc, &ctx);
}

MfClassicError mf_classic_poller_sync_read_block(
    Nfc* nfc,
    uint8_t block_num,
    MfClassicKey* key,
    MfClassicKeyType key_type,
    MfClassicBlock* data) {
    MfcSyncCtx ctx = {.op = MfcSyncOpReadBlock, .block_num = block_num, .key = key, .key_type = key_type, .out = data};
    return mfc_sync_run(nfc, &ctx);
}

MfClassicError mf_classic_poller_sync_write_block(
    Nfc* nfc,
    uint8_t block_num,
    MfClassicKey* key,
    MfClassicKeyType key_type,
    MfClassicBlock* data) {
    MfcSyncCtx ctx = {
        .op = MfcSyncOpWriteBlock, .block_num = block_num, .key = key, .key_type = key_type, .out = data};
    return mfc_sync_run(nfc, &ctx);
}

MfClassicError mf_classic_poller_sync_detect_type(Nfc* nfc, MfClassicType* type) {
    MfcSyncCtx ctx = {.op = MfcSyncOpDetectType};
    const MfClassicError error = mfc_sync_run(nfc, &ctx);
    if(error == MfClassicErrorNone && type) *type = ctx.type;
    return error;
}

/* ---- read with a key set ---- */

typedef struct {
    const MfClassicDeviceKeys* keys;
    MfClassicData* data;
    MfClassicError error;
    volatile bool done;
} MfcSyncReadCtx;

static NfcCommand mfc_sync_read_callback(NfcGenericEvent event, void* context) {
    MfcSyncReadCtx* ctx = context;
    MfClassicPoller* poller = event.instance;
    const MfClassicPollerEvent* mfc_event = event.event_data;

    if(mfc_event->type == MfClassicPollerEventTypeRequestMode) {
        mfc_event->data->poller_mode.mode = MfClassicPollerModeRead;
    } else if(mfc_event->type == MfClassicPollerEventTypeRequestReadSector) {
        const uint8_t sector = mfc_event->data->read_sector_request_data.sector_num;
        if(ctx->keys->key_a_mask & (1ULL << sector)) {
            mfc_event->data->read_sector_request_data.key = ctx->keys->key_a[sector];
            mfc_event->data->read_sector_request_data.key_type = MfClassicKeyTypeA;
            mfc_event->data->read_sector_request_data.key_provided = true;
        } else if(ctx->keys->key_b_mask & (1ULL << sector)) {
            mfc_event->data->read_sector_request_data.key = ctx->keys->key_b[sector];
            mfc_event->data->read_sector_request_data.key_type = MfClassicKeyTypeB;
            mfc_event->data->read_sector_request_data.key_provided = true;
        } else {
            mfc_event->data->read_sector_request_data.key_provided = false;
        }
    } else if(mfc_event->type == MfClassicPollerEventTypeSuccess) {
        mf_classic_copy(ctx->data, mf_classic_poller_get_data(poller));
        ctx->error = MfClassicErrorNone;
        ctx->done = true;
        return NfcCommandStop;
    } else if(mfc_event->type == MfClassicPollerEventTypeFail) {
        ctx->error = MfClassicErrorProtocol;
        ctx->done = true;
        return NfcCommandStop;
    }
    return NfcCommandContinue;
}

MfClassicError
    mf_classic_poller_sync_read(Nfc* nfc, const MfClassicDeviceKeys* keys, MfClassicData* data) {
    NfcPoller* poller = nfc_poller_alloc(nfc, NfcProtocolMfClassic);
    if(!poller) return MfClassicErrorProtocol;
    MfcSyncReadCtx ctx = {.keys = keys, .data = data, .error = MfClassicErrorTimeout, .done = false};
    nfc_poller_start(poller, mfc_sync_read_callback, &ctx);
    const NfcPlatform* platform = nfc_platform_get();
    while(!ctx.done) {
        platform->delay_ms(10);
    }
    nfc_poller_stop(poller);
    nfc_poller_free(poller);
    return ctx.error;
}
