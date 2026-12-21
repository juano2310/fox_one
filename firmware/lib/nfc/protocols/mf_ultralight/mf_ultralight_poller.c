#include "mf_ultralight_poller.h"

#include <nfc/nfc_poller_i.h>
#include <nfc/protocols/iso14443_3a/iso14443_3a_poller_i.h>

#include <furi.h>
#include <stdlib.h>
#include <string.h>

/* The PN532 runs the anticollision and MIFARE command layer. READ (0x30) and
 * WRITE (0xA2) go through InDataExchange; GET_VERSION, READ_SIG, READ_CNT,
 * PWD_AUTH and FAST_READ are raw frames (InCommunicateThru, CRC by the chip),
 * because InDataExchange answers them as plain MIFARE and would not pass the
 * card's NAK or long answers through cleanly. */

#define MFU_POLLER_FWT (60000U)

typedef enum {
    MfUltralightPollerStateIdle,
    MfUltralightPollerStateRequestMode,
    MfUltralightPollerStateReadVersion,
    MfUltralightPollerStateGetFeatureSet,
    MfUltralightPollerStateReadSignature,
    MfUltralightPollerStateAuth,
    MfUltralightPollerStateReadPages,
    MfUltralightPollerStateReadCounters,
    MfUltralightPollerStateReadFailed,
    MfUltralightPollerStateReadSuccess,
    MfUltralightPollerStateRequestWriteData,
    MfUltralightPollerStateWritePages,
    MfUltralightPollerStateWriteFail,
    MfUltralightPollerStateWriteSuccess,
    MfUltralightPollerStateNum,
} MfUltralightPollerState;

struct MfUltralightPoller {
    Iso14443_3aPoller* iso14443_3a_poller;
    Nfc* nfc;
    MfUltralightPollerState state;
    MfUltralightData* data;
    MfUltralightPollerMode mode;
    uint32_t feature_set;
    uint16_t pages_read;
    uint16_t pages_total;
    uint8_t current_page;
    MfUltralightError error;
    MfUltralightPollerAuthContext auth_context;

    NfcGenericCallback callback;
    void* context;
    MfUltralightPollerEvent mfu_event;
    MfUltralightPollerEventData mfu_event_data;
    NfcGenericEvent general_event;
};

static MfUltralightError mf_ultralight_error_from_pn532(uint8_t error) {
    switch(error) {
    case PN532_ERROR_NONE:
        return MfUltralightErrorNone;
    case PN532_ERROR_TIMEOUT:
    case PN532_ERROR_CARD_GONE:
        return MfUltralightErrorTimeout;
    case PN532_ERROR_MIFARE_AUTH:
        return MfUltralightErrorAuth;
    default:
        return MfUltralightErrorProtocol;
    }
}

/* ---- commands ---- */

MfUltralightError mf_ultralight_poller_read_page(
    MfUltralightPoller* instance,
    uint8_t start_page,
    MfUltralightPageReadCommandData* data) {
    uint8_t buffer[16];
    const uint8_t error =
        pn532_mifare_read(nfc_get_pn532(instance->nfc), nfc_get_tg(instance->nfc), start_page, buffer);
    if(error != PN532_ERROR_NONE) return mf_ultralight_error_from_pn532(error);
    for(int i = 0; i < 4; i++) memcpy(data->page[i].data, buffer + i * 4, 4);
    return MfUltralightErrorNone;
}

MfUltralightError mf_ultralight_poller_write_page(
    MfUltralightPoller* instance,
    uint8_t page,
    const MfUltralightPage* data) {
    const uint8_t error = pn532_mifare_write_page(
        nfc_get_pn532(instance->nfc), nfc_get_tg(instance->nfc), page, data->data);
    return mf_ultralight_error_from_pn532(error);
}

static MfUltralightError mf_ultralight_poller_raw(
    MfUltralightPoller* instance,
    const uint8_t* command,
    size_t command_length,
    uint8_t* response,
    size_t capacity,
    size_t* response_length) {
    uint8_t rx[64];
    size_t rx_length = 0;
    const uint8_t error = pn532_in_communicate_thru(
        nfc_get_pn532(instance->nfc), command, command_length, rx, sizeof(rx), &rx_length, 200);
    if(error != PN532_ERROR_NONE) return mf_ultralight_error_from_pn532(error);
    if(rx_length > capacity) rx_length = capacity;
    memcpy(response, rx, rx_length);
    if(response_length) *response_length = rx_length;
    return MfUltralightErrorNone;
}

MfUltralightError
    mf_ultralight_poller_read_version(MfUltralightPoller* instance, MfUltralightVersion* data) {
    const uint8_t command[] = {MF_ULTRALIGHT_CMD_GET_VERSION};
    uint8_t response[10];
    size_t length = 0;
    const MfUltralightError error =
        mf_ultralight_poller_raw(instance, command, sizeof(command), response, sizeof(response), &length);
    if(error != MfUltralightErrorNone) return error;
    if(length < 8) return MfUltralightErrorProtocol;
    memcpy(data, response, sizeof(MfUltralightVersion));
    return MfUltralightErrorNone;
}

MfUltralightError
    mf_ultralight_poller_read_signature(MfUltralightPoller* instance, MfUltralightSignature* data) {
    const uint8_t command[] = {MF_ULTRALIGHT_CMD_READ_SIG, 0x00};
    uint8_t response[34];
    size_t length = 0;
    const MfUltralightError error =
        mf_ultralight_poller_raw(instance, command, sizeof(command), response, sizeof(response), &length);
    if(error != MfUltralightErrorNone) return error;
    if(length < MF_ULTRALIGHT_SIGNATURE_SIZE) return MfUltralightErrorProtocol;
    memcpy(data->data, response, MF_ULTRALIGHT_SIGNATURE_SIZE);
    return MfUltralightErrorNone;
}

MfUltralightError mf_ultralight_poller_read_counter(
    MfUltralightPoller* instance,
    uint8_t counter_num,
    MfUltralightCounter* data) {
    const uint8_t command[] = {MF_ULTRALIGHT_CMD_READ_CNT, counter_num};
    uint8_t response[5];
    size_t length = 0;
    const MfUltralightError error =
        mf_ultralight_poller_raw(instance, command, sizeof(command), response, sizeof(response), &length);
    if(error != MfUltralightErrorNone) return error;
    if(length < 3) return MfUltralightErrorProtocol;
    data->data[0] = response[0];
    data->data[1] = response[1];
    data->data[2] = response[2];
    return MfUltralightErrorNone;
}

MfUltralightError mf_ultralight_poller_read_tearing_flag(
    MfUltralightPoller* instance,
    uint8_t tearing_flag_num,
    MfUltralightTearingFlag* data) {
    const uint8_t command[] = {MF_ULTRALIGHT_CMD_CHECK_TEARING, tearing_flag_num};
    uint8_t response[3];
    size_t length = 0;
    const MfUltralightError error =
        mf_ultralight_poller_raw(instance, command, sizeof(command), response, sizeof(response), &length);
    if(error != MfUltralightErrorNone) return error;
    if(length < 1) return MfUltralightErrorProtocol;
    data->data = response[0];
    return MfUltralightErrorNone;
}

MfUltralightError
    mf_ultralight_poller_auth_pwd(MfUltralightPoller* instance, MfUltralightPollerAuthContext* data) {
    uint8_t command[5] = {MF_ULTRALIGHT_CMD_PWD_AUTH};
    memcpy(command + 1, data->password.data, MF_ULTRALIGHT_AUTH_PASSWORD_SIZE);
    uint8_t response[4];
    size_t length = 0;
    const MfUltralightError error =
        mf_ultralight_poller_raw(instance, command, sizeof(command), response, sizeof(response), &length);
    if(error != MfUltralightErrorNone) return MfUltralightErrorAuth;
    if(length < MF_ULTRALIGHT_AUTH_PACK_SIZE) return MfUltralightErrorAuth;
    memcpy(data->pack.data, response, MF_ULTRALIGHT_AUTH_PACK_SIZE);
    return MfUltralightErrorNone;
}

const MfUltralightData* mf_ultralight_poller_get_data(const MfUltralightPoller* instance) {
    return instance->data;
}

/* ---- state machine ---- */

static NfcCommand mfu_handler_request_mode(MfUltralightPoller* instance) {
    iso14443_3a_copy(
        instance->data->iso14443_3a_data, iso14443_3a_poller_get_data(instance->iso14443_3a_poller));
    instance->pages_read = 0;
    instance->current_page = 0;
    instance->mfu_event.type = MfUltralightPollerEventTypeRequestMode;
    instance->mfu_event_data.poller_mode = MfUltralightPollerModeRead;
    const NfcCommand command = instance->callback(instance->general_event, instance->context);
    instance->mode = instance->mfu_event_data.poller_mode;
    instance->state = MfUltralightPollerStateReadVersion;
    return command;
}

static NfcCommand mfu_handler_read_version(MfUltralightPoller* instance) {
    if(mf_ultralight_poller_read_version(instance, &instance->data->version) == MfUltralightErrorNone) {
        instance->data->type = mf_ultralight_get_type_by_version(&instance->data->version);
    } else {
        /* No GET_VERSION: a plain Ultralight or NTAG203; the card has to be
         * selected again after the NAK. */
        iso14443_3a_poller_activate(instance->iso14443_3a_poller, NULL);
        instance->data->type = MfUltralightTypeOrigin;
    }
    instance->state = MfUltralightPollerStateGetFeatureSet;
    return NfcCommandContinue;
}

static NfcCommand mfu_handler_get_feature_set(MfUltralightPoller* instance) {
    instance->feature_set = mf_ultralight_get_feature_support_set(instance->data->type);
    instance->pages_total = mf_ultralight_get_pages_total(instance->data->type);
    instance->data->pages_total = instance->pages_total;
    instance->state = MfUltralightPollerStateReadSignature;
    return NfcCommandContinue;
}

static NfcCommand mfu_handler_read_signature(MfUltralightPoller* instance) {
    if(mf_ultralight_support_feature(instance->feature_set, MfUltralightFeatureSupportReadSignature)) {
        mf_ultralight_poller_read_signature(instance, &instance->data->signature);
        iso14443_3a_poller_activate(instance->iso14443_3a_poller, NULL);
    }
    instance->state = MfUltralightPollerStateAuth;
    return NfcCommandContinue;
}

static NfcCommand mfu_handler_auth(MfUltralightPoller* instance) {
    instance->state = MfUltralightPollerStateReadPages;
    if(!mf_ultralight_support_feature(instance->feature_set, MfUltralightFeatureSupportPasswordAuth)) {
        return NfcCommandContinue;
    }
    instance->mfu_event.type = MfUltralightPollerEventTypeAuthRequest;
    instance->mfu_event_data.auth_context.skip_auth = false;
    instance->mfu_event_data.auth_context.auth_success = false;
    instance->callback(instance->general_event, instance->context);
    if(instance->mfu_event_data.auth_context.skip_auth) {
        return NfcCommandContinue;
    }
    instance->auth_context.password = instance->mfu_event_data.auth_context.password;
    const MfUltralightError error = mf_ultralight_poller_auth_pwd(instance, &instance->auth_context);
    if(error == MfUltralightErrorNone) {
        instance->auth_context.auth_success = true;
        instance->mfu_event.type = MfUltralightPollerEventTypeAuthSuccess;
        instance->mfu_event_data.auth_context = instance->auth_context;
        instance->callback(instance->general_event, instance->context);
    } else {
        instance->auth_context.auth_success = false;
        instance->mfu_event.type = MfUltralightPollerEventTypeAuthFailed;
        instance->callback(instance->general_event, instance->context);
        iso14443_3a_poller_activate(instance->iso14443_3a_poller, NULL);
    }
    return NfcCommandContinue;
}

static NfcCommand mfu_handler_read_pages(MfUltralightPoller* instance) {
    MfUltralightPageReadCommandData data;
    const uint16_t start = instance->pages_read;
    instance->error = mf_ultralight_poller_read_page(instance, (uint8_t)start, &data);
    if(instance->error == MfUltralightErrorNone) {
        for(int i = 0; i < 4 && (start + i) < instance->pages_total; i++) {
            instance->data->page[start + i] = data.page[i];
            if(instance->pages_read < instance->pages_total) instance->pages_read++;
        }
        instance->data->pages_read = instance->pages_read;
        if(instance->pages_read >= instance->pages_total) {
            instance->state = MfUltralightPollerStateReadSuccess;
        }
    } else {
        /* A read failure past some pages still counts as a partial read. */
        instance->state =
            instance->pages_read > 0 ? MfUltralightPollerStateReadSuccess : MfUltralightPollerStateReadFailed;
    }
    return NfcCommandContinue;
}

static NfcCommand mfu_handler_read_fail(MfUltralightPoller* instance) {
    iso14443_3a_poller_halt(instance->iso14443_3a_poller);
    instance->mfu_event.type = MfUltralightPollerEventTypeReadFailed;
    instance->mfu_event_data.error = instance->error;
    const NfcCommand command = instance->callback(instance->general_event, instance->context);
    instance->state = MfUltralightPollerStateIdle;
    return command;
}

static NfcCommand mfu_handler_read_success(MfUltralightPoller* instance) {
    instance->mfu_event.type = MfUltralightPollerEventTypeReadSuccess;
    const NfcCommand command = instance->callback(instance->general_event, instance->context);
    if(instance->mode == MfUltralightPollerModeRead) {
        iso14443_3a_poller_halt(instance->iso14443_3a_poller);
        instance->state = MfUltralightPollerStateIdle;
    } else {
        instance->state = MfUltralightPollerStateRequestWriteData;
    }
    return command;
}

static NfcCommand mfu_handler_request_write_data(MfUltralightPoller* instance) {
    instance->current_page = 4;
    instance->mfu_event.type = MfUltralightPollerEventTypeRequestWriteData;
    instance->callback(instance->general_event, instance->context);
    const MfUltralightData* write_data = instance->mfu_event_data.write_data;
    if(write_data == NULL || write_data->type != instance->data->type) {
        instance->mfu_event.type = MfUltralightPollerEventTypeCardMismatch;
        instance->callback(instance->general_event, instance->context);
        instance->state = MfUltralightPollerStateWriteFail;
    } else {
        instance->state = MfUltralightPollerStateWritePages;
    }
    return NfcCommandContinue;
}

static NfcCommand mfu_handler_write_pages(MfUltralightPoller* instance) {
    const MfUltralightData* write_data = instance->mfu_event_data.write_data;
    const uint8_t end_page = mf_ultralight_get_write_end_page(write_data->type);
    if(instance->current_page >= end_page) {
        instance->state = MfUltralightPollerStateWriteSuccess;
        return NfcCommandContinue;
    }
    const MfUltralightError error =
        mf_ultralight_poller_write_page(instance, instance->current_page, &write_data->page[instance->current_page]);
    if(error != MfUltralightErrorNone) {
        instance->error = error;
        instance->state = MfUltralightPollerStateWriteFail;
    } else {
        instance->current_page++;
    }
    return NfcCommandContinue;
}

static NfcCommand mfu_handler_write_fail(MfUltralightPoller* instance) {
    iso14443_3a_poller_halt(instance->iso14443_3a_poller);
    instance->mfu_event.type = MfUltralightPollerEventTypeWriteFail;
    const NfcCommand command = instance->callback(instance->general_event, instance->context);
    instance->state = MfUltralightPollerStateIdle;
    return command;
}

static NfcCommand mfu_handler_write_success(MfUltralightPoller* instance) {
    iso14443_3a_poller_halt(instance->iso14443_3a_poller);
    instance->mfu_event.type = MfUltralightPollerEventTypeWriteSuccess;
    const NfcCommand command = instance->callback(instance->general_event, instance->context);
    instance->state = MfUltralightPollerStateIdle;
    return command;
}

typedef NfcCommand (*MfUltralightPollerHandler)(MfUltralightPoller* instance);

static const MfUltralightPollerHandler mfu_handlers[MfUltralightPollerStateNum] = {
    [MfUltralightPollerStateRequestMode] = mfu_handler_request_mode,
    [MfUltralightPollerStateReadVersion] = mfu_handler_read_version,
    [MfUltralightPollerStateGetFeatureSet] = mfu_handler_get_feature_set,
    [MfUltralightPollerStateReadSignature] = mfu_handler_read_signature,
    [MfUltralightPollerStateAuth] = mfu_handler_auth,
    [MfUltralightPollerStateReadPages] = mfu_handler_read_pages,
    [MfUltralightPollerStateReadCounters] = NULL,
    [MfUltralightPollerStateReadFailed] = mfu_handler_read_fail,
    [MfUltralightPollerStateReadSuccess] = mfu_handler_read_success,
    [MfUltralightPollerStateRequestWriteData] = mfu_handler_request_write_data,
    [MfUltralightPollerStateWritePages] = mfu_handler_write_pages,
    [MfUltralightPollerStateWriteFail] = mfu_handler_write_fail,
    [MfUltralightPollerStateWriteSuccess] = mfu_handler_write_success,
};

/* ---- plumbing ---- */

static NfcGenericInstance* mf_ultralight_poller_alloc(void* prev) {
    Iso14443_3aPoller* iso3a = prev;
    MfUltralightPoller* instance = calloc(1, sizeof(MfUltralightPoller));
    instance->iso14443_3a_poller = iso3a;
    instance->nfc = iso14443_3a_poller_get_nfc(iso3a);
    instance->data = mf_ultralight_alloc();
    instance->general_event.protocol = NfcProtocolMfUltralight;
    instance->general_event.instance = instance;
    instance->general_event.event_data = &instance->mfu_event;
    instance->mfu_event.data = &instance->mfu_event_data;
    return instance;
}

static void mf_ultralight_poller_free_impl(NfcGenericInstance* instance) {
    MfUltralightPoller* poller = instance;
    mf_ultralight_free(poller->data);
    free(poller);
}

static void mf_ultralight_poller_set_callback(
    NfcGenericInstance* instance,
    NfcGenericCallback callback,
    void* context) {
    MfUltralightPoller* poller = instance;
    poller->callback = callback;
    poller->context = context;
}

static NfcCommand mf_ultralight_poller_run(NfcGenericEvent event, void* context) {
    furi_assert(event.protocol == NfcProtocolIso14443_3a);
    MfUltralightPoller* instance = context;
    const Iso14443_3aPollerEvent* iso3a_event = event.event_data;
    NfcCommand command = NfcCommandContinue;

    if(iso3a_event->type == Iso14443_3aPollerEventTypeReady) {
        if(instance->state == MfUltralightPollerStateIdle) {
            instance->state = MfUltralightPollerStateRequestMode;
        }
        command = mfu_handlers[instance->state](instance);
    } else if(iso3a_event->type == Iso14443_3aPollerEventTypeError) {
        instance->mfu_event.type = MfUltralightPollerEventTypeReadFailed;
        instance->mfu_event_data.error = MfUltralightErrorNotPresent;
        command = instance->callback(instance->general_event, instance->context);
    }
    return command;
}

static bool mf_ultralight_poller_detect(NfcGenericEvent event, void* context) {
    furi_assert(event.protocol == NfcProtocolIso14443_3a);
    MfUltralightPoller* instance = context;
    const Iso14443_3aPollerEvent* iso3a_event = event.event_data;
    if(iso3a_event->type != Iso14443_3aPollerEventTypeReady) return false;
    return mf_ultralight_detect_protocol(iso14443_3a_poller_get_data(instance->iso14443_3a_poller));
}

static const NfcDeviceData* mf_ultralight_poller_get_data_generic(const NfcGenericInstance* instance) {
    const MfUltralightPoller* poller = instance;
    return poller->data;
}

const NfcPollerBase nfc_poller_mf_ultralight = {
    .protocol = NfcProtocolMfUltralight,
    .alloc = mf_ultralight_poller_alloc,
    .free = mf_ultralight_poller_free_impl,
    .set_callback = mf_ultralight_poller_set_callback,
    .run = mf_ultralight_poller_run,
    .detect = mf_ultralight_poller_detect,
    .get_data = mf_ultralight_poller_get_data_generic,
};
