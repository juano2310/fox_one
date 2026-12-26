#include "iso14443_4b_poller.h"

#include <nfc/nfc_poller_i.h>
#include <nfc/protocols/iso14443_3b/iso14443_3b.h>

#include <furi.h>
#include <stdlib.h>
#include <string.h>

/* Both pollers for type B live here: the base (Iso14443_3b) does the
 * activation via InListPassiveTarget 106B (the PN532 also sends ATTRIB), and
 * the Iso14443_4b poller exchanges ISO-DEP blocks via InDataExchange. */

/* ---- base: Iso14443_3b ---- */

typedef enum {
    Iso3bStateIdle,
    Iso3bStateReady,
} Iso3bState;

typedef enum {
    Iso14443_3bPollerEventTypeError,
    Iso14443_3bPollerEventTypeReady,
} Iso14443_3bPollerEventType;

typedef union {
    Iso14443_3bError error;
} Iso14443_3bPollerEventData;

typedef struct {
    Iso14443_3bPollerEventType type;
    Iso14443_3bPollerEventData* data;
} Iso14443_3bPollerEvent;

typedef struct {
    Nfc* nfc;
    Iso3bState state;
    Iso14443_3bData* data;
    NfcGenericCallback callback;
    void* context;
    Iso14443_3bPollerEvent event;
    Iso14443_3bPollerEventData event_data;
    NfcGenericEvent general_event;
} Iso14443_3bPoller;

static NfcGenericInstance* iso14443_3b_poller_alloc(void* prev) {
    Iso14443_3bPoller* instance = calloc(1, sizeof(Iso14443_3bPoller));
    instance->nfc = prev;
    instance->data = iso14443_3b_alloc();
    instance->general_event.protocol = NfcProtocolIso14443_3b;
    instance->general_event.instance = instance;
    instance->general_event.event_data = &instance->event;
    instance->event.data = &instance->event_data;
    return instance;
}

static void iso14443_3b_poller_free_impl(NfcGenericInstance* instance) {
    Iso14443_3bPoller* poller = instance;
    iso14443_3b_free(poller->data);
    free(poller);
}

static void iso14443_3b_poller_set_callback(
    NfcGenericInstance* instance,
    NfcGenericCallback callback,
    void* context) {
    Iso14443_3bPoller* poller = instance;
    poller->callback = callback;
    poller->context = context;
}

static bool iso14443_3b_poller_activate(Iso14443_3bPoller* instance) {
    Pn532TargetB target;
    if(!pn532_read_passive_target_b(nfc_get_pn532(instance->nfc), 0x00, &target, 80)) {
        instance->state = Iso3bStateIdle;
        return false;
    }
    nfc_set_target_b(instance->nfc, &target);
    iso14443_3b_set_atqb(instance->data, target.atqb);
    instance->state = Iso3bStateReady;
    return true;
}

static NfcCommand iso14443_3b_poller_run(NfcGenericEvent event, void* context) {
    Iso14443_3bPoller* instance = context;
    NfcEvent* nfc_event = event.event_data;
    NfcCommand command = NfcCommandContinue;
    if(nfc_event->type == NfcEventTypePollerReady) {
        if(instance->state != Iso3bStateReady) {
            if(iso14443_3b_poller_activate(instance)) {
                instance->event.type = Iso14443_3bPollerEventTypeReady;
                instance->event_data.error = Iso14443_3bErrorNone;
                command = instance->callback(instance->general_event, instance->context);
            }
        } else {
            instance->event.type = Iso14443_3bPollerEventTypeReady;
            instance->event_data.error = Iso14443_3bErrorNone;
            command = instance->callback(instance->general_event, instance->context);
        }
    }
    if(command == NfcCommandReset) instance->state = Iso3bStateIdle;
    return command;
}

static bool iso14443_3b_poller_detect(NfcGenericEvent event, void* context) {
    Iso14443_3bPoller* instance = context;
    NfcEvent* nfc_event = event.event_data;
    if(nfc_event->type != NfcEventTypePollerReady) return false;
    return iso14443_3b_poller_activate(instance);
}

static const NfcDeviceData* iso14443_3b_poller_get_data_generic(const NfcGenericInstance* instance) {
    const Iso14443_3bPoller* poller = instance;
    return poller->data;
}

const NfcPollerBase nfc_poller_iso14443_3b = {
    .protocol = NfcProtocolIso14443_3b,
    .alloc = iso14443_3b_poller_alloc,
    .free = iso14443_3b_poller_free_impl,
    .set_callback = iso14443_3b_poller_set_callback,
    .run = iso14443_3b_poller_run,
    .detect = iso14443_3b_poller_detect,
    .get_data = iso14443_3b_poller_get_data_generic,
};

/* ---- Iso14443_4b ---- */

struct Iso14443_4bPoller {
    Iso14443_3bPoller* iso14443_3b_poller;
    Nfc* nfc;
    Iso14443_4bData* data;
    NfcGenericCallback callback;
    void* context;
    Iso14443_4bPollerEvent event;
    Iso14443_4bPollerEventData event_data;
    NfcGenericEvent general_event;
};

static NfcGenericInstance* iso14443_4b_poller_alloc(void* prev) {
    Iso14443_3bPoller* iso3b = prev;
    Iso14443_4bPoller* instance = calloc(1, sizeof(Iso14443_4bPoller));
    instance->iso14443_3b_poller = iso3b;
    instance->nfc = iso3b->nfc;
    instance->data = iso14443_4b_alloc();
    instance->general_event.protocol = NfcProtocolIso14443_4b;
    instance->general_event.instance = instance;
    instance->general_event.event_data = &instance->event;
    instance->event.data = &instance->event_data;
    return instance;
}

static void iso14443_4b_poller_free_impl(NfcGenericInstance* instance) {
    Iso14443_4bPoller* poller = instance;
    iso14443_4b_free(poller->data);
    free(poller);
}

static void iso14443_4b_poller_set_callback(
    NfcGenericInstance* instance,
    NfcGenericCallback callback,
    void* context) {
    Iso14443_4bPoller* poller = instance;
    poller->callback = callback;
    poller->context = context;
}

const Iso14443_4bData* iso14443_4b_poller_get_data(const Iso14443_4bPoller* instance) {
    return instance->data;
}

Iso14443_4bError iso14443_4b_poller_send_block(
    Iso14443_4bPoller* instance,
    const BitBuffer* tx_buffer,
    BitBuffer* rx_buffer) {
    uint8_t response[264];
    size_t response_length = 0;
    bool more = false;
    const Pn532* pn532 = nfc_get_pn532(instance->nfc);
    const uint8_t tg = nfc_get_tg(instance->nfc);
    const uint8_t error = pn532_in_data_exchange(
        pn532,
        tg,
        bit_buffer_get_data(tx_buffer),
        bit_buffer_get_size_bytes(tx_buffer),
        response,
        sizeof(response),
        &response_length,
        &more,
        500);
    if(error == PN532_ERROR_TIMEOUT || error == PN532_ERROR_CARD_GONE) return Iso14443_4bErrorTimeout;
    if(error != PN532_ERROR_NONE) return Iso14443_4bErrorProtocol;
    bit_buffer_copy_bytes(rx_buffer, response, response_length);
    while(more) {
        const uint8_t next = pn532_in_data_exchange(
            pn532, tg, NULL, 0, response, sizeof(response), &response_length, &more, 500);
        if(next != PN532_ERROR_NONE) return Iso14443_4bErrorProtocol;
        bit_buffer_append_bytes(rx_buffer, response, response_length);
    }
    return Iso14443_4bErrorNone;
}

Iso14443_4bError iso14443_4b_poller_halt(Iso14443_4bPoller* instance) {
    pn532_in_deselect(nfc_get_pn532(instance->nfc), 0);
    return Iso14443_4bErrorNone;
}

static NfcCommand iso14443_4b_poller_run(NfcGenericEvent event, void* context) {
    furi_assert(event.protocol == NfcProtocolIso14443_3b);
    Iso14443_4bPoller* instance = context;
    const Iso14443_3bPollerEvent* iso3b_event = event.event_data;
    NfcCommand command = NfcCommandContinue;
    if(iso3b_event->type == Iso14443_3bPollerEventTypeReady) {
        iso14443_3b_copy(
            iso14443_4b_get_base_data(instance->data), instance->iso14443_3b_poller->data);
        instance->event.type = Iso14443_4bPollerEventTypeReady;
        instance->event_data.error = Iso14443_4bErrorNone;
        command = instance->callback(instance->general_event, instance->context);
    } else {
        instance->event.type = Iso14443_4bPollerEventTypeError;
        instance->event_data.error = Iso14443_4bErrorNotPresent;
        command = instance->callback(instance->general_event, instance->context);
    }
    return command;
}

static bool iso14443_4b_poller_detect(NfcGenericEvent event, void* context) {
    furi_assert(event.protocol == NfcProtocolIso14443_3b);
    Iso14443_4bPoller* instance = context;
    const Iso14443_3bPollerEvent* iso3b_event = event.event_data;
    return iso3b_event->type == Iso14443_3bPollerEventTypeReady &&
           iso14443_3b_supports_iso14443_4(instance->iso14443_3b_poller->data);
}

static const NfcDeviceData* iso14443_4b_poller_get_data_generic(const NfcGenericInstance* instance) {
    const Iso14443_4bPoller* poller = instance;
    return poller->data;
}

const NfcPollerBase nfc_poller_iso14443_4b = {
    .protocol = NfcProtocolIso14443_4b,
    .alloc = iso14443_4b_poller_alloc,
    .free = iso14443_4b_poller_free_impl,
    .set_callback = iso14443_4b_poller_set_callback,
    .run = iso14443_4b_poller_run,
    .detect = iso14443_4b_poller_detect,
    .get_data = iso14443_4b_poller_get_data_generic,
};
