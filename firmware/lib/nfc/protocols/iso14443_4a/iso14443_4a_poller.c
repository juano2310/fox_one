#include "iso14443_4a_poller.h"

#include <nfc/nfc_poller_i.h>
#include <nfc/protocols/iso14443_3a/iso14443_3a_poller_i.h>

#include <furi.h>
#include <stdlib.h>
#include <string.h>

typedef enum {
    Iso14443_4aPollerStateIdle,
    Iso14443_4aPollerStateReady,
} Iso14443_4aPollerState;

struct Iso14443_4aPoller {
    Iso14443_3aPoller* iso14443_3a_poller;
    Nfc* nfc;
    Iso14443_4aPollerState state;
    Iso14443_4aData* data;

    NfcGenericCallback callback;
    void* context;

    Iso14443_4aPollerEvent iso14443_4a_event;
    Iso14443_4aPollerEventData iso14443_4a_event_data;
    NfcGenericEvent general_event;
};

static NfcGenericInstance* iso14443_4a_poller_alloc(void* prev) {
    Iso14443_3aPoller* iso3a = prev;
    Iso14443_4aPoller* instance = calloc(1, sizeof(Iso14443_4aPoller));
    instance->iso14443_3a_poller = iso3a;
    instance->nfc = iso14443_3a_poller_get_nfc(iso3a);
    instance->data = iso14443_4a_alloc();
    instance->general_event.protocol = NfcProtocolIso14443_4a;
    instance->general_event.instance = instance;
    instance->general_event.event_data = &instance->iso14443_4a_event;
    instance->iso14443_4a_event.data = &instance->iso14443_4a_event_data;
    return instance;
}

static void iso14443_4a_poller_free_impl(NfcGenericInstance* instance) {
    Iso14443_4aPoller* poller = instance;
    iso14443_4a_free(poller->data);
    free(poller);
}

static void iso14443_4a_poller_set_callback(
    NfcGenericInstance* instance,
    NfcGenericCallback callback,
    void* context) {
    Iso14443_4aPoller* poller = instance;
    poller->callback = callback;
    poller->context = context;
}

const Iso14443_4aData* iso14443_4a_poller_get_data(const Iso14443_4aPoller* instance) {
    return instance->data;
}

Iso14443_4aError iso14443_4a_poller_read_ats(Iso14443_4aPoller* instance, Iso14443_4aAtsData* data) {
    /* The ATS is the RATS answer the PN532 kept at activation. */
    const Pn532TargetA* target = nfc_get_target_a(instance->nfc);
    if(target->ats_length < 1) return Iso14443_4aErrorProtocol;
    const uint8_t tl = target->ats[0];
    data->tl = tl;
    size_t index = 1;
    data->t0 = 0;
    data->ta_1 = 0;
    data->tb_1 = 0;
    data->tc_1 = 0;
    if(tl >= 2 && index < target->ats_length) {
        data->t0 = target->ats[index++];
        if(data->t0 & 0x10 && index < target->ats_length) data->ta_1 = target->ats[index++];
        if(data->t0 & 0x20 && index < target->ats_length) data->tb_1 = target->ats[index++];
        if(data->t0 & 0x40 && index < target->ats_length) data->tc_1 = target->ats[index++];
    }
    const size_t historical = index < tl && tl <= target->ats_length ? (size_t)tl - index : 0;
    simple_array_init(data->t1_tk, historical);
    if(historical) memcpy(simple_array_get_data(data->t1_tk), target->ats + index, historical);
    return Iso14443_4aErrorNone;
}

static Iso14443_4aError iso14443_4a_poller_activate(Iso14443_4aPoller* instance) {
    iso14443_3a_copy(
        instance->data->iso14443_3a_data, iso14443_3a_poller_get_data(instance->iso14443_3a_poller));
    if(iso14443_4a_poller_read_ats(instance, &instance->data->ats_data) != Iso14443_4aErrorNone) {
        /* No ATS: not an ISO 14443-4 card after all. */
        return Iso14443_4aErrorProtocol;
    }
    instance->state = Iso14443_4aPollerStateReady;
    return Iso14443_4aErrorNone;
}

Iso14443_4aError iso14443_4a_poller_send_block(
    Iso14443_4aPoller* instance,
    const BitBuffer* tx_buffer,
    BitBuffer* rx_buffer) {
    uint8_t response[PN532_DATA_MAX];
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
    if(error == PN532_ERROR_TIMEOUT || error == PN532_ERROR_CARD_GONE) return Iso14443_4aErrorTimeout;
    if(error != PN532_ERROR_NONE) return Iso14443_4aErrorProtocol;
    bit_buffer_copy_bytes(rx_buffer, response, response_length);
    /* Chaining: pull the rest (MI set) and append. */
    while(more) {
        const uint8_t next = pn532_in_data_exchange(
            pn532, tg, NULL, 0, response, sizeof(response), &response_length, &more, 500);
        if(next != PN532_ERROR_NONE) return Iso14443_4aErrorProtocol;
        bit_buffer_append_bytes(rx_buffer, response, response_length);
    }
    return Iso14443_4aErrorNone;
}

Iso14443_4aError iso14443_4a_poller_send_chain_block(
    Iso14443_4aPoller* instance,
    const BitBuffer* tx_buffer,
    BitBuffer* rx_buffer) {
    return iso14443_4a_poller_send_block(instance, tx_buffer, rx_buffer);
}

Iso14443_4aError iso14443_4a_poller_send_receive_ready_block(
    Iso14443_4aPoller* instance,
    bool acknowledged,
    const BitBuffer* tx_buffer,
    BitBuffer* rx_buffer) {
    (void)acknowledged;
    /* The PN532 handles R-blocks; nothing extra to send. */
    (void)instance;
    (void)tx_buffer;
    bit_buffer_reset(rx_buffer);
    return Iso14443_4aErrorNone;
}

Iso14443_4aError iso14443_4a_poller_send_supervisory_block(
    Iso14443_4aPoller* instance,
    bool deselect,
    const BitBuffer* tx_buffer,
    BitBuffer* rx_buffer) {
    (void)tx_buffer;
    bit_buffer_reset(rx_buffer);
    if(deselect) {
        return iso14443_4a_poller_halt(instance);
    }
    return Iso14443_4aErrorNone;
}

Iso14443_4aError iso14443_4a_poller_halt(Iso14443_4aPoller* instance) {
    pn532_in_deselect(nfc_get_pn532(instance->nfc), 0);
    instance->state = Iso14443_4aPollerStateIdle;
    iso14443_3a_poller_halt(instance->iso14443_3a_poller);
    return Iso14443_4aErrorNone;
}

static NfcCommand iso14443_4a_poller_run(NfcGenericEvent event, void* context) {
    furi_assert(event.protocol == NfcProtocolIso14443_3a);
    Iso14443_4aPoller* instance = context;
    const Iso14443_3aPollerEvent* iso3a_event = event.event_data;
    NfcCommand command = NfcCommandContinue;

    if(iso3a_event->type == Iso14443_3aPollerEventTypeReady) {
        if(instance->state != Iso14443_4aPollerStateReady) {
            const Iso14443_4aError error = iso14443_4a_poller_activate(instance);
            instance->iso14443_4a_event.type =
                error == Iso14443_4aErrorNone ? Iso14443_4aPollerEventTypeReady : Iso14443_4aPollerEventTypeError;
            instance->iso14443_4a_event_data.error = error;
        } else {
            instance->iso14443_4a_event.type = Iso14443_4aPollerEventTypeReady;
            instance->iso14443_4a_event_data.error = Iso14443_4aErrorNone;
        }
        command = instance->callback(instance->general_event, instance->context);
    } else if(iso3a_event->type == Iso14443_3aPollerEventTypeError) {
        instance->iso14443_4a_event.type = Iso14443_4aPollerEventTypeError;
        instance->iso14443_4a_event_data.error = Iso14443_4aErrorNotPresent;
        command = instance->callback(instance->general_event, instance->context);
    }
    return command;
}

static bool iso14443_4a_poller_detect(NfcGenericEvent event, void* context) {
    furi_assert(event.protocol == NfcProtocolIso14443_3a);
    Iso14443_4aPoller* instance = context;
    const Iso14443_3aPollerEvent* iso3a_event = event.event_data;
    if(iso3a_event->type != Iso14443_3aPollerEventTypeReady) return false;
    return iso14443_3a_supports_iso14443_4(
        iso14443_3a_poller_get_data(instance->iso14443_3a_poller));
}

static const NfcDeviceData* iso14443_4a_poller_get_data_generic(const NfcGenericInstance* instance) {
    return iso14443_4a_poller_get_data(instance);
}

const NfcPollerBase nfc_poller_iso14443_4a = {
    .protocol = NfcProtocolIso14443_4a,
    .alloc = iso14443_4a_poller_alloc,
    .free = iso14443_4a_poller_free_impl,
    .set_callback = iso14443_4a_poller_set_callback,
    .run = iso14443_4a_poller_run,
    .detect = iso14443_4a_poller_detect,
    .get_data = iso14443_4a_poller_get_data_generic,
};
