#include "nfc_poller_i.h"
#include "nfc_platform.h"

#include <stdlib.h>

#define NFC_POLLER_CHAIN_MAX 4

typedef struct {
    NfcProtocol protocol;
    const NfcPollerBase* base;
    NfcGenericInstance* instance;
} NfcPollerNode;

struct NfcPoller {
    Nfc* nfc;
    NfcProtocol protocol;
    NfcPollerNode chain[NFC_POLLER_CHAIN_MAX]; /* base..tail */
    size_t chain_size;

    NfcGenericCallback callback;
    NfcGenericCallbackEx callback_ex;
    void* context;
    bool detached; /* detect mode */
};

const NfcPollerBase* nfc_poller_get_base(NfcProtocol protocol) {
    switch(protocol) {
    case NfcProtocolIso14443_3a:
        return &nfc_poller_iso14443_3a;
    case NfcProtocolIso14443_4a:
        return &nfc_poller_iso14443_4a;
    case NfcProtocolIso14443_3b:
        return &nfc_poller_iso14443_3b;
    case NfcProtocolIso14443_4b:
        return &nfc_poller_iso14443_4b;
    case NfcProtocolMfUltralight:
        return &nfc_poller_mf_ultralight;
    case NfcProtocolMfClassic:
        return &nfc_poller_mf_classic;
    case NfcProtocolFelica:
        return &nfc_poller_felica;
    default:
        return NULL; /* no poller for this protocol on the PN532 */
    }
}

NfcPoller* nfc_poller_alloc(Nfc* nfc, NfcProtocol protocol) {
    const NfcPollerBase* base = nfc_poller_get_base(protocol);
    if(!base) return NULL;

    NfcPoller* instance = calloc(1, sizeof(NfcPoller));
    if(!instance) return NULL;
    instance->nfc = nfc;
    instance->protocol = protocol;

    /* Protocols from the requested one up to a base: reverse into base..tail. */
    NfcProtocol stack[NFC_POLLER_CHAIN_MAX];
    size_t depth = 0;
    NfcProtocol p = protocol;
    while(p != NfcProtocolInvalid && depth < NFC_POLLER_CHAIN_MAX) {
        stack[depth++] = p;
        p = nfc_protocol_get_parent(p);
    }
    instance->chain_size = depth;
    void* prev = nfc;
    for(size_t i = 0; i < depth; i++) {
        NfcProtocol node_protocol = stack[depth - 1 - i];
        const NfcPollerBase* node_base = nfc_poller_get_base(node_protocol);
        instance->chain[i].protocol = node_protocol;
        instance->chain[i].base = node_base;
        instance->chain[i].instance = node_base->alloc(prev);
        prev = instance->chain[i].instance;
    }
    return instance;
}

void nfc_poller_free(NfcPoller* instance) {
    if(!instance) return;
    /* Free tail first (children hold references to parents). */
    for(size_t i = instance->chain_size; i > 0; i--) {
        instance->chain[i - 1].base->free(instance->chain[i - 1].instance);
    }
    free(instance);
}

static NfcPollerNode* nfc_poller_tail(NfcPoller* instance) {
    return &instance->chain[instance->chain_size - 1];
}

/* Chain the callbacks: each node calls the next node's run; the tail calls the
 * user's callback. The base node is started from nfc_start. */
static void nfc_poller_link(NfcPoller* instance) {
    for(size_t i = 0; i + 1 < instance->chain_size; i++) {
        NfcPollerNode* node = &instance->chain[i];
        NfcPollerNode* next = &instance->chain[i + 1];
        node->base->set_callback(node->instance, next->base->run, next->instance);
    }
}

static NfcCommand nfc_poller_start_callback(NfcEvent event, void* context) {
    NfcPoller* instance = context;
    NfcPollerNode* base = &instance->chain[0];
    NfcGenericEvent generic = {
        .protocol = NfcProtocolInvalid,
        .instance = instance->nfc,
        .event_data = &event,
    };
    return base->base->run(generic, base->instance);
}

void nfc_poller_start(NfcPoller* instance, NfcGenericCallback callback, void* context) {
    instance->callback = callback;
    instance->context = context;
    nfc_poller_tail(instance)->base->set_callback(nfc_poller_tail(instance)->instance, callback, context);
    nfc_poller_link(instance);
    nfc_config(instance->nfc, NfcModePoller, NfcTechIso14443a);
    nfc_start(instance->nfc, nfc_poller_start_callback, instance);
}

/* start_ex: the tail callback also gets the parent event. We wrap it. */
static NfcCommand nfc_poller_tail_ex(NfcGenericEvent event, void* context) {
    NfcPoller* instance = context;
    NfcGenericEventEx ex = {
        .poller = event.instance,
        .parent_event_data = event.event_data,
    };
    return instance->callback_ex(ex, instance->context);
}

void nfc_poller_start_ex(NfcPoller* instance, NfcGenericCallbackEx callback, void* context) {
    instance->callback_ex = callback;
    instance->context = context;
    nfc_poller_tail(instance)->base->set_callback(nfc_poller_tail(instance)->instance, nfc_poller_tail_ex, instance);
    nfc_poller_link(instance);
    nfc_config(instance->nfc, NfcModePoller, NfcTechIso14443a);
    nfc_start(instance->nfc, nfc_poller_start_callback, instance);
}

void nfc_poller_stop(NfcPoller* instance) {
    nfc_stop(instance->nfc);
}

/* ---- detect ---- */

typedef struct {
    NfcPoller* poller;
    volatile bool detected;
    volatile bool done;
} NfcPollerDetectCtx;

static NfcCommand nfc_poller_detect_callback(NfcEvent event, void* context) {
    NfcPollerDetectCtx* ctx = context;
    NfcPoller* instance = ctx->poller;
    /* Walk the chain's detect functions; all must pass. */
    bool detected = true;
    void* prev_instance = instance->nfc;
    NfcGenericEvent generic = {
        .protocol = NfcProtocolInvalid,
        .instance = instance->nfc,
        .event_data = &event,
    };
    for(size_t i = 0; i < instance->chain_size && detected; i++) {
        NfcPollerNode* node = &instance->chain[i];
        generic.instance = prev_instance;
        detected = node->base->detect ? node->base->detect(generic, node->instance) : true;
        generic.protocol = node->protocol;
        prev_instance = node->instance;
    }
    if(event.type == NfcEventTypePollerReady) {
        ctx->detected = detected;
        ctx->done = true;
        return NfcCommandStop;
    }
    return NfcCommandContinue;
}

bool nfc_poller_detect(NfcPoller* instance) {
    NfcPollerDetectCtx ctx = {.poller = instance, .detected = false, .done = false};
    nfc_config(instance->nfc, NfcModePoller, NfcTechIso14443a);
    nfc_start(instance->nfc, nfc_poller_detect_callback, &ctx);
    const NfcPlatform* platform = nfc_platform_get();
    while(!ctx.done) {
        platform->delay_ms(10);
    }
    nfc_stop(instance->nfc);
    return ctx.detected;
}

NfcProtocol nfc_poller_get_protocol(const NfcPoller* instance) {
    return instance->protocol;
}

const NfcDeviceData* nfc_poller_get_data(const NfcPoller* instance) {
    const NfcPollerNode* tail = &instance->chain[instance->chain_size - 1];
    return tail->base->get_data(tail->instance);
}
