#include "mf_classic_poller.h"

#include <nfc/nfc_poller_i.h>
#include <nfc/protocols/iso14443_3a/iso14443_3a_poller_i.h>

#include <furi.h>
#include <stdlib.h>
#include <string.h>

/* The PN532 runs Crypto1: InDataExchange with the AUTH_A/AUTH_B command and
 * then READ/WRITE (pn532_mifare_*). A wrong key leaves the card idle, so the
 * iso14443-3a layer re-selects it before the next sector. The read mode walks
 * the sectors, asking the app for each sector's key, and gathers the blocks. */

typedef enum {
    MfClassicPollerStateIdle,
    MfClassicPollerStateRequestMode,
    MfClassicPollerStateRequestSector,
    MfClassicPollerStateReadSector,
    MfClassicPollerStateSuccess,
    MfClassicPollerStateFail,
    MfClassicPollerStateNum,
} MfClassicPollerState;

struct MfClassicPoller {
    Iso14443_3aPoller* iso14443_3a_poller;
    Nfc* nfc;
    MfClassicPollerState state;
    MfClassicData* data;
    MfClassicPollerMode mode;
    bool card_detected;
    uint8_t current_sector;
    uint8_t total_sectors;
    MfClassicKey current_key;
    MfClassicKeyType current_key_type;
    bool current_key_provided;

    NfcGenericCallback callback;
    void* context;
    MfClassicPollerEvent mfc_event;
    MfClassicPollerEventData mfc_event_data;
    NfcGenericEvent general_event;
};

static MfClassicError mf_classic_error_from_pn532(uint8_t error) {
    switch(error) {
    case PN532_ERROR_NONE:
        return MfClassicErrorNone;
    case PN532_ERROR_MIFARE_AUTH:
        return MfClassicErrorAuth;
    case PN532_ERROR_TIMEOUT:
    case PN532_ERROR_CARD_GONE:
        return MfClassicErrorTimeout;
    default:
        return MfClassicErrorProtocol;
    }
}

static const uint8_t* mf_classic_poller_uid4(MfClassicPoller* instance) {
    const Pn532TargetA* target = nfc_get_target_a(instance->nfc);
    return target->uid + (target->uid_length > 4 ? target->uid_length - 4 : 0);
}

MfClassicError mf_classic_poller_auth(
    MfClassicPoller* instance,
    uint8_t block_num,
    MfClassicKey* key,
    MfClassicKeyType key_type,
    MfClassicAuthContext* data,
    bool backdoor_auth) {
    (void)backdoor_auth;
    const uint8_t error = pn532_mifare_auth(
        nfc_get_pn532(instance->nfc),
        nfc_get_tg(instance->nfc),
        block_num,
        key_type == MfClassicKeyTypeB,
        key->data,
        mf_classic_poller_uid4(instance));
    if(data) {
        data->block_num = block_num;
        data->key = *key;
        data->key_type = key_type;
    }
    return mf_classic_error_from_pn532(error);
}

MfClassicError mf_classic_poller_halt(MfClassicPoller* instance) {
    pn532_in_release(nfc_get_pn532(instance->nfc), 0);
    iso14443_3a_poller_halt(instance->iso14443_3a_poller);
    instance->state = MfClassicPollerStateIdle;
    return MfClassicErrorNone;
}

MfClassicError
    mf_classic_poller_read_block(MfClassicPoller* instance, uint8_t block_num, MfClassicBlock* data) {
    const uint8_t error =
        pn532_mifare_read(nfc_get_pn532(instance->nfc), nfc_get_tg(instance->nfc), block_num, data->data);
    return mf_classic_error_from_pn532(error);
}

MfClassicError
    mf_classic_poller_write_block(MfClassicPoller* instance, uint8_t block_num, MfClassicBlock* data) {
    const uint8_t error = pn532_mifare_write(
        nfc_get_pn532(instance->nfc), nfc_get_tg(instance->nfc), block_num, data->data);
    return mf_classic_error_from_pn532(error);
}

const MfClassicData* mf_classic_poller_get_data(const MfClassicPoller* instance) {
    return instance->data;
}

static MfClassicType mf_classic_type_from_atqa_sak(const Iso14443_3aData* iso) {
    uint8_t atqa[2];
    iso14443_3a_get_atqa(iso, atqa);
    const uint8_t sak = iso14443_3a_get_sak(iso);
    if(sak == 0x09) return MfClassicTypeMini;
    if(sak == 0x18) return MfClassicType4k;
    (void)atqa;
    return MfClassicType1k;
}

/* ---- read state machine ---- */

static NfcCommand mfc_handler_request_mode(MfClassicPoller* instance) {
    iso14443_3a_copy(
        instance->data->iso14443_3a_data, iso14443_3a_poller_get_data(instance->iso14443_3a_poller));
    instance->data->type = mf_classic_type_from_atqa_sak(instance->data->iso14443_3a_data);
    instance->total_sectors = mf_classic_get_total_sectors_num(instance->data->type);
    instance->current_sector = 0;

    if(!instance->card_detected) {
        instance->card_detected = true;
        instance->mfc_event.type = MfClassicPollerEventTypeCardDetected;
        instance->callback(instance->general_event, instance->context);
    }

    instance->mfc_event.type = MfClassicPollerEventTypeRequestMode;
    instance->mfc_event_data.poller_mode.mode = MfClassicPollerModeRead;
    instance->mfc_event_data.poller_mode.data = instance->data;
    const NfcCommand command = instance->callback(instance->general_event, instance->context);
    instance->mode = instance->mfc_event_data.poller_mode.mode;
    instance->state = MfClassicPollerStateRequestSector;
    return command;
}

static NfcCommand mfc_handler_request_sector(MfClassicPoller* instance) {
    if(instance->current_sector >= instance->total_sectors) {
        instance->state = MfClassicPollerStateSuccess;
        return NfcCommandContinue;
    }
    instance->mfc_event.type = MfClassicPollerEventTypeRequestReadSector;
    instance->mfc_event_data.read_sector_request_data.sector_num = instance->current_sector;
    instance->mfc_event_data.read_sector_request_data.key_provided = false;
    instance->mfc_event_data.read_sector_request_data.key_type = MfClassicKeyTypeA;
    const NfcCommand command = instance->callback(instance->general_event, instance->context);

    if(!instance->mfc_event_data.read_sector_request_data.key_provided) {
        /* The app has no key for this sector: skip it. */
        instance->current_sector++;
        return command;
    }
    instance->current_key = instance->mfc_event_data.read_sector_request_data.key;
    instance->current_key_type = instance->mfc_event_data.read_sector_request_data.key_type;
    instance->current_key_provided = true;
    instance->state = MfClassicPollerStateReadSector;
    return command;
}

static NfcCommand mfc_handler_read_sector(MfClassicPoller* instance) {
    const uint8_t sector = instance->current_sector;
    const uint8_t first = mf_classic_get_first_block_num_of_sector(sector);
    const uint8_t count = mf_classic_get_blocks_num_in_sector(sector);
    const uint8_t trailer = first + count - 1;

    /* Authenticate once for the sector (any block authenticates the whole sector). */
    MfClassicError error =
        mf_classic_poller_auth(instance, first, &instance->current_key, instance->current_key_type, NULL, false);
    if(error == MfClassicErrorNone) {
        const uint64_t key = ((uint64_t)instance->current_key.data[0] << 40) |
                             ((uint64_t)instance->current_key.data[1] << 32) |
                             ((uint64_t)instance->current_key.data[2] << 24) |
                             ((uint64_t)instance->current_key.data[3] << 16) |
                             ((uint64_t)instance->current_key.data[4] << 8) |
                             instance->current_key.data[5];
        mf_classic_set_key_found(instance->data, sector, instance->current_key_type, key);
        instance->mfc_event.type = instance->current_key_type == MfClassicKeyTypeA ?
                                       MfClassicPollerEventTypeFoundKeyA :
                                       MfClassicPollerEventTypeFoundKeyB;
        instance->callback(instance->general_event, instance->context);

        for(uint8_t i = 0; i < count; i++) {
            MfClassicBlock block;
            if(mf_classic_poller_read_block(instance, first + i, &block) == MfClassicErrorNone) {
                if((first + i) == trailer) {
                    /* Keep the key we used; store access bytes and key B area. */
                    MfClassicSectorTrailer* sec_tr =
                        mf_classic_get_sector_trailer_by_sector(instance->data, sector);
                    memcpy(&sec_tr->access_bits, &block.data[6], 4);
                }
                mf_classic_set_block_read(instance->data, first + i, &block);
            }
        }
        instance->mfc_event.type = MfClassicPollerEventTypeDataUpdate;
        mf_classic_get_read_sectors_and_keys(
            instance->data,
            &instance->mfc_event_data.data_update.sectors_read,
            &instance->mfc_event_data.data_update.keys_found);
        instance->mfc_event_data.data_update.current_sector = sector;
        instance->callback(instance->general_event, instance->context);
    } else {
        /* Auth failed: the card dropped, select it again for the next sector. */
        iso14443_3a_poller_activate(instance->iso14443_3a_poller, NULL);
    }
    instance->current_sector++;
    instance->state = MfClassicPollerStateRequestSector;
    return NfcCommandContinue;
}

static NfcCommand mfc_handler_success(MfClassicPoller* instance) {
    iso14443_3a_poller_halt(instance->iso14443_3a_poller);
    instance->mfc_event.type = MfClassicPollerEventTypeSuccess;
    const NfcCommand command = instance->callback(instance->general_event, instance->context);
    instance->state = MfClassicPollerStateIdle;
    return command;
}

static NfcCommand mfc_handler_fail(MfClassicPoller* instance) {
    iso14443_3a_poller_halt(instance->iso14443_3a_poller);
    instance->mfc_event.type = MfClassicPollerEventTypeFail;
    const NfcCommand command = instance->callback(instance->general_event, instance->context);
    instance->state = MfClassicPollerStateIdle;
    return command;
}

typedef NfcCommand (*MfClassicPollerHandler)(MfClassicPoller* instance);

static const MfClassicPollerHandler mfc_handlers[MfClassicPollerStateNum] = {
    [MfClassicPollerStateRequestMode] = mfc_handler_request_mode,
    [MfClassicPollerStateRequestSector] = mfc_handler_request_sector,
    [MfClassicPollerStateReadSector] = mfc_handler_read_sector,
    [MfClassicPollerStateSuccess] = mfc_handler_success,
    [MfClassicPollerStateFail] = mfc_handler_fail,
};

/* ---- plumbing ---- */

static NfcGenericInstance* mf_classic_poller_alloc(void* prev) {
    Iso14443_3aPoller* iso3a = prev;
    MfClassicPoller* instance = calloc(1, sizeof(MfClassicPoller));
    instance->iso14443_3a_poller = iso3a;
    instance->nfc = iso14443_3a_poller_get_nfc(iso3a);
    instance->data = mf_classic_alloc();
    instance->general_event.protocol = NfcProtocolMfClassic;
    instance->general_event.instance = instance;
    instance->general_event.event_data = &instance->mfc_event;
    instance->mfc_event.data = &instance->mfc_event_data;
    return instance;
}

static void mf_classic_poller_free_impl(NfcGenericInstance* instance) {
    MfClassicPoller* poller = instance;
    mf_classic_free(poller->data);
    free(poller);
}

static void mf_classic_poller_set_callback(
    NfcGenericInstance* instance,
    NfcGenericCallback callback,
    void* context) {
    MfClassicPoller* poller = instance;
    poller->callback = callback;
    poller->context = context;
}

static NfcCommand mf_classic_poller_run(NfcGenericEvent event, void* context) {
    furi_assert(event.protocol == NfcProtocolIso14443_3a);
    MfClassicPoller* instance = context;
    const Iso14443_3aPollerEvent* iso3a_event = event.event_data;
    NfcCommand command = NfcCommandContinue;

    if(iso3a_event->type == Iso14443_3aPollerEventTypeReady) {
        if(instance->state == MfClassicPollerStateIdle) {
            instance->state = MfClassicPollerStateRequestMode;
        }
        command = mfc_handlers[instance->state](instance);
    } else if(iso3a_event->type == Iso14443_3aPollerEventTypeError) {
        if(instance->card_detected) {
            instance->card_detected = false;
            instance->mfc_event.type = MfClassicPollerEventTypeCardLost;
            command = instance->callback(instance->general_event, instance->context);
            instance->state = MfClassicPollerStateIdle;
        }
    }
    return command;
}

static bool mf_classic_poller_detect(NfcGenericEvent event, void* context) {
    furi_assert(event.protocol == NfcProtocolIso14443_3a);
    MfClassicPoller* instance = context;
    const Iso14443_3aPollerEvent* iso3a_event = event.event_data;
    if(iso3a_event->type != Iso14443_3aPollerEventTypeReady) return false;
    const Iso14443_3aData* iso = iso14443_3a_poller_get_data(instance->iso14443_3a_poller);
    const uint8_t sak = iso14443_3a_get_sak(iso);
    return sak == 0x08 || sak == 0x09 || sak == 0x18 || sak == 0x88;
}

static const NfcDeviceData* mf_classic_poller_get_data_generic(const NfcGenericInstance* instance) {
    const MfClassicPoller* poller = instance;
    return poller->data;
}

const NfcPollerBase nfc_poller_mf_classic = {
    .protocol = NfcProtocolMfClassic,
    .alloc = mf_classic_poller_alloc,
    .free = mf_classic_poller_free_impl,
    .set_callback = mf_classic_poller_set_callback,
    .run = mf_classic_poller_run,
    .detect = mf_classic_poller_detect,
    .get_data = mf_classic_poller_get_data_generic,
};
