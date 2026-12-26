#include "iso14443_3a_poller_i.h"

#include <nfc/nfc_poller_i.h>
#include <nfc/helpers/iso14443_crc.h>

#include <stdlib.h>
#include <string.h>

#define ISO14443_3A_POLLER_FWT (60000U)

static NfcGenericInstance* iso14443_3a_poller_alloc(void* prev) {
    Nfc* nfc = prev;
    Iso14443_3aPoller* instance = calloc(1, sizeof(Iso14443_3aPoller));
    instance->nfc = nfc;
    instance->state = Iso14443_3aPollerStateIdle;
    instance->general_event.protocol = NfcProtocolIso14443_3a;
    instance->general_event.instance = instance;
    instance->general_event.event_data = &instance->iso14443_3a_event;
    instance->iso14443_3a_event.data = &instance->iso14443_3a_event_data;
    return instance;
}

static void iso14443_3a_poller_free_impl(NfcGenericInstance* instance) {
    free(instance);
}

static void iso14443_3a_poller_set_callback(
    NfcGenericInstance* instance,
    NfcGenericCallback callback,
    void* context) {
    Iso14443_3aPoller* poller = instance;
    poller->callback = callback;
    poller->context = context;
}

Nfc* iso14443_3a_poller_get_nfc(Iso14443_3aPoller* instance) {
    return instance->nfc;
}

const Iso14443_3aData* iso14443_3a_poller_get_data(const Iso14443_3aPoller* instance) {
    return &instance->data;
}

Iso14443_3aError iso14443_3a_poller_activate(Iso14443_3aPoller* instance, Iso14443_3aData* data) {
    Pn532TargetA target;
    const Pn532* pn532 = nfc_get_pn532(instance->nfc);
    if(!pn532_read_passive_target_a(pn532, &target, 80)) {
        instance->state = Iso14443_3aPollerStateIdle;
        return Iso14443_3aErrorNotPresent;
    }
    nfc_set_target_a(instance->nfc, &target);
    /* The air order is LSB first; the PN532 gives SENS_RES MSB first. */
    instance->data.atqa[0] = target.atqa[1];
    instance->data.atqa[1] = target.atqa[0];
    instance->data.sak = target.sak;
    instance->data.uid_len = target.uid_length;
    memcpy(instance->data.uid, target.uid, target.uid_length);
    instance->state = Iso14443_3aPollerStateActivated;
    if(data) *data = instance->data;
    return Iso14443_3aErrorNone;
}

Iso14443_3aError iso14443_3a_poller_halt(Iso14443_3aPoller* instance) {
    pn532_in_release(nfc_get_pn532(instance->nfc), 0);
    instance->state = Iso14443_3aPollerStateIdle;
    return Iso14443_3aErrorNone;
}

Iso14443_3aError iso14443_3a_poller_check_presence(Iso14443_3aPoller* instance) {
    Pn532TargetA target;
    return pn532_read_passive_target_a(nfc_get_pn532(instance->nfc), &target, 50) ?
               Iso14443_3aErrorNone :
               Iso14443_3aErrorNotPresent;
}

Iso14443_3aError iso14443_3a_poller_txrx(
    Iso14443_3aPoller* instance,
    const BitBuffer* tx_buffer,
    BitBuffer* rx_buffer,
    uint32_t fwt) {
    const NfcError error = nfc_poller_trx(instance->nfc, tx_buffer, rx_buffer, fwt);
    if(error == NfcErrorTimeout) return Iso14443_3aErrorTimeout;
    if(error != NfcErrorNone) return Iso14443_3aErrorCommunication;
    return Iso14443_3aErrorNone;
}

Iso14443_3aError iso14443_3a_poller_send_standard_frame(
    Iso14443_3aPoller* instance,
    const BitBuffer* tx_buffer,
    BitBuffer* rx_buffer,
    uint32_t fwt) {
    /* The PN532 (InCommunicateThru with CRC on) adds and checks the CRC. */
    const NfcError error = nfc_poller_trx(instance->nfc, tx_buffer, rx_buffer, fwt);
    if(error == NfcErrorTimeout) return Iso14443_3aErrorTimeout;
    if(error != NfcErrorNone) return Iso14443_3aErrorCommunication;
    return Iso14443_3aErrorNone;
}

Iso14443_3aError iso14443_3a_poller_txrx_custom_parity(
    Iso14443_3aPoller* instance,
    const BitBuffer* tx_buffer,
    BitBuffer* rx_buffer,
    uint32_t fwt) {
    const NfcError error = nfc_iso14443a_poller_trx_custom_parity(instance->nfc, tx_buffer, rx_buffer, fwt);
    if(error == NfcErrorTimeout) return Iso14443_3aErrorTimeout;
    if(error != NfcErrorNone) return Iso14443_3aErrorCommunication;
    return Iso14443_3aErrorNone;
}

static NfcCommand iso14443_3a_poller_run(NfcGenericEvent event, void* context) {
    Iso14443_3aPoller* instance = context;
    NfcEvent* nfc_event = event.event_data;
    NfcCommand command = NfcCommandContinue;

    if(nfc_event->type == NfcEventTypePollerReady) {
        if(instance->state != Iso14443_3aPollerStateActivated) {
            const Iso14443_3aError error = iso14443_3a_poller_activate(instance, NULL);
            if(error == Iso14443_3aErrorNone) {
                instance->iso14443_3a_event.type = Iso14443_3aPollerEventTypeReady;
                instance->iso14443_3a_event_data.error = error;
                command = instance->callback(instance->general_event, instance->context);
            } else if(error != Iso14443_3aErrorNotPresent) {
                instance->iso14443_3a_event.type = Iso14443_3aPollerEventTypeError;
                instance->iso14443_3a_event_data.error = error;
                command = instance->callback(instance->general_event, instance->context);
            }
            /* NotPresent: stay quiet and keep polling. */
        } else {
            instance->iso14443_3a_event.type = Iso14443_3aPollerEventTypeReady;
            instance->iso14443_3a_event_data.error = Iso14443_3aErrorNone;
            command = instance->callback(instance->general_event, instance->context);
        }
    }

    if(command == NfcCommandReset) {
        instance->state = Iso14443_3aPollerStateIdle;
    }
    return command;
}

static bool iso14443_3a_poller_detect(NfcGenericEvent event, void* context) {
    Iso14443_3aPoller* instance = context;
    NfcEvent* nfc_event = event.event_data;
    if(nfc_event->type != NfcEventTypePollerReady) return false;
    return iso14443_3a_poller_activate(instance, NULL) == Iso14443_3aErrorNone;
}

static const NfcDeviceData* iso14443_3a_poller_get_data_generic(const NfcGenericInstance* instance) {
    return iso14443_3a_poller_get_data(instance);
}

const NfcPollerBase nfc_poller_iso14443_3a = {
    .protocol = NfcProtocolIso14443_3a,
    .alloc = iso14443_3a_poller_alloc,
    .free = iso14443_3a_poller_free_impl,
    .set_callback = iso14443_3a_poller_set_callback,
    .run = iso14443_3a_poller_run,
    .detect = iso14443_3a_poller_detect,
    .get_data = iso14443_3a_poller_get_data_generic,
};
