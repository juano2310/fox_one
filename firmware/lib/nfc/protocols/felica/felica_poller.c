#include "felica.h"

#include <nfc/nfc_poller_i.h>
#include <furi.h>
#include <stdlib.h>
#include <string.h>

/* FeliCa on the PN532: InListPassiveTarget at 212 kbps does the polling. Only
 * the IDm/PMm (the card number) are gathered here; the block protocol would
 * need InDataExchange FeliCa commands, which no catalog app uses yet. */

typedef enum {
    FelicaPollerStateIdle,
    FelicaPollerStateReady,
} FelicaPollerState;

typedef enum {
    FelicaPollerEventTypeError,
    FelicaPollerEventTypeReady,
} FelicaPollerEventType;

typedef union {
    FelicaError error;
} FelicaPollerEventData;

typedef struct {
    FelicaPollerEventType type;
    FelicaPollerEventData* data;
} FelicaPollerEvent;

typedef struct {
    Nfc* nfc;
    FelicaPollerState state;
    FelicaData* data;
    NfcGenericCallback callback;
    void* context;
    FelicaPollerEvent event;
    FelicaPollerEventData event_data;
    NfcGenericEvent general_event;
} FelicaPoller;

static NfcGenericInstance* felica_poller_alloc(void* prev) {
    FelicaPoller* instance = calloc(1, sizeof(FelicaPoller));
    instance->nfc = prev;
    instance->data = felica_alloc();
    instance->general_event.protocol = NfcProtocolFelica;
    instance->general_event.instance = instance;
    instance->general_event.event_data = &instance->event;
    instance->event.data = &instance->event_data;
    return instance;
}

static void felica_poller_free_impl(NfcGenericInstance* instance) {
    FelicaPoller* poller = instance;
    felica_free(poller->data);
    free(poller);
}

static void felica_poller_set_callback(
    NfcGenericInstance* instance,
    NfcGenericCallback callback,
    void* context) {
    FelicaPoller* poller = instance;
    poller->callback = callback;
    poller->context = context;
}

static bool felica_poller_activate(FelicaPoller* instance) {
    Pn532TargetF target;
    if(!pn532_read_passive_target_f(nfc_get_pn532(instance->nfc), false, 0xFFFF, &target, 80)) {
        instance->state = FelicaPollerStateIdle;
        return false;
    }
    nfc_set_target_f(instance->nfc, &target);
    memcpy(instance->data->idm.data, target.idm, 8);
    memcpy(instance->data->pmm.data, target.pmm, 8);
    instance->state = FelicaPollerStateReady;
    return true;
}

static NfcCommand felica_poller_run(NfcGenericEvent event, void* context) {
    FelicaPoller* instance = context;
    NfcEvent* nfc_event = event.event_data;
    NfcCommand command = NfcCommandContinue;
    if(nfc_event->type == NfcEventTypePollerReady) {
        if(instance->state != FelicaPollerStateReady) {
            if(felica_poller_activate(instance)) {
                instance->event.type = FelicaPollerEventTypeReady;
                instance->event_data.error = FelicaErrorNone;
                command = instance->callback(instance->general_event, instance->context);
            }
        } else {
            instance->event.type = FelicaPollerEventTypeReady;
            instance->event_data.error = FelicaErrorNone;
            command = instance->callback(instance->general_event, instance->context);
        }
    }
    if(command == NfcCommandReset) instance->state = FelicaPollerStateIdle;
    return command;
}

static bool felica_poller_detect(NfcGenericEvent event, void* context) {
    FelicaPoller* instance = context;
    NfcEvent* nfc_event = event.event_data;
    if(nfc_event->type != NfcEventTypePollerReady) return false;
    return felica_poller_activate(instance);
}

static const NfcDeviceData* felica_poller_get_data_generic(const NfcGenericInstance* instance) {
    const FelicaPoller* poller = instance;
    return poller->data;
}

const NfcPollerBase nfc_poller_felica = {
    .protocol = NfcProtocolFelica,
    .alloc = felica_poller_alloc,
    .free = felica_poller_free_impl,
    .set_callback = felica_poller_set_callback,
    .run = felica_poller_run,
    .detect = felica_poller_detect,
    .get_data = felica_poller_get_data_generic,
};
