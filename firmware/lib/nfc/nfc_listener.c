#include "nfc_listener.h"
#include "nfc_i.h"
#include "nfc_platform.h"

#include <nfc/protocols/iso14443_3a/iso14443_3a.h>
#include <nfc/protocols/iso14443_4a/iso14443_4a.h>
#include <nfc/protocols/iso14443_4a/iso14443_4a_listener.h>

#include <furi.h>
#include <stdlib.h>
#include <string.h>

/* ISO 14443-4A emulation through TgInitAsTarget (PICC mode): the PN532 answers
 * REQA/anticollision/RATS itself, then each reader APDU comes through TgGetData
 * and the app answers with nfc_listener_tx / iso14443_4a_listener_send_block
 * (TgSetData). The emulated UID starts with 0x08 (the PN532 forces it). */

#define NFC_LISTENER_FRAME_CAPACITY 266

struct NfcListener {
    Nfc* nfc;
    NfcProtocol protocol;
    void* data; /* Iso14443_4aData* or Iso14443_3aData* */

    NfcGenericCallback callback;
    void* context;
    volatile bool running;
    NfcPlatformThread* thread;

    BitBuffer* rx;
    BitBuffer* tx;
    bool tx_ready;

    Iso14443_4aListenerEvent iso4a_event;
    Iso14443_4aListenerEventData iso4a_event_data;
    NfcGenericEvent general_event;
};

static bool nfc_listener_protocol_supported(NfcProtocol protocol) {
    return protocol == NfcProtocolIso14443_4a || protocol == NfcProtocolIso14443_3a;
}

NfcListener* nfc_listener_alloc(Nfc* nfc, NfcProtocol protocol, const NfcDeviceData* data) {
    if(!nfc_listener_protocol_supported(protocol)) {
        /* The PN532 cannot emulate this protocol. */
        return NULL;
    }
    NfcListener* instance = calloc(1, sizeof(NfcListener));
    instance->nfc = nfc;
    instance->protocol = protocol;
    instance->rx = bit_buffer_alloc(NFC_LISTENER_FRAME_CAPACITY);
    instance->tx = bit_buffer_alloc(NFC_LISTENER_FRAME_CAPACITY);
    if(protocol == NfcProtocolIso14443_4a) {
        instance->data = iso14443_4a_alloc();
        iso14443_4a_copy(instance->data, data);
    } else {
        instance->data = iso14443_3a_alloc();
        iso14443_3a_copy(instance->data, data);
    }
    instance->general_event.protocol = protocol;
    instance->general_event.instance = instance;
    instance->general_event.event_data = &instance->iso4a_event;
    instance->iso4a_event.data = &instance->iso4a_event_data;
    instance->iso4a_event_data.buffer = instance->rx;
    return instance;
}

void nfc_listener_free(NfcListener* instance) {
    if(!instance) return;
    if(instance->running) nfc_listener_stop(instance);
    if(instance->protocol == NfcProtocolIso14443_4a) {
        iso14443_4a_free(instance->data);
    } else {
        iso14443_3a_free(instance->data);
    }
    bit_buffer_free(instance->rx);
    bit_buffer_free(instance->tx);
    free(instance);
}

static Iso14443_3aData* nfc_listener_iso3a(NfcListener* instance) {
    if(instance->protocol == NfcProtocolIso14443_4a) {
        return iso14443_4a_get_base_data(instance->data);
    }
    return instance->data;
}

static void nfc_listener_build_config(NfcListener* instance, Pn532TargetConfig* config) {
    memset(config, 0, sizeof(*config));
    config->mode = PN532_TARGET_MODE_PASSIVE_ONLY | PN532_TARGET_MODE_PICC_ONLY;
    Iso14443_3aData* iso = nfc_listener_iso3a(instance);
    uint8_t atqa[2];
    iso14443_3a_get_atqa(iso, atqa);
    /* SENS_RES as sent by the PN532 (MSB first). */
    config->sens_res[0] = atqa[1];
    config->sens_res[1] = atqa[0];
    size_t uid_len = 0;
    const uint8_t* uid = iso14443_3a_get_uid(iso, &uid_len);
    /* The PN532 forces the first UID byte to 0x08; it uses the next three. */
    config->nfcid1t[0] = uid_len >= 2 ? uid[1] : 0x01;
    config->nfcid1t[1] = uid_len >= 3 ? uid[2] : 0x02;
    config->nfcid1t[2] = uid_len >= 4 ? uid[3] : 0x03;
    config->sel_res = iso14443_3a_get_sak(iso);
    if(instance->protocol == NfcProtocolIso14443_4a) {
        uint32_t historical_count = 0;
        const uint8_t* historical =
            iso14443_4a_get_historical_bytes(instance->data, &historical_count);
        if(historical_count > sizeof(config->historical_bytes)) {
            historical_count = sizeof(config->historical_bytes);
        }
        memcpy(config->historical_bytes, historical, historical_count);
        config->historical_bytes_length = (uint8_t)historical_count;
    }
}

Iso14443_4aError
    iso14443_4a_listener_send_block(Iso14443_4aListener* instance_, const BitBuffer* tx_buffer) {
    NfcListener* instance = (NfcListener*)instance_;
    const uint8_t error = pn532_tg_set_data(
        nfc_get_pn532(instance->nfc), bit_buffer_get_data(tx_buffer), bit_buffer_get_size_bytes(tx_buffer));
    instance->tx_ready = true;
    return error == PN532_ERROR_NONE ? Iso14443_4aErrorNone : Iso14443_4aErrorProtocol;
}

Iso14443_3aError iso14443_3a_listener_tx(Iso14443_3aListener* instance_, const BitBuffer* tx_buffer) {
    NfcListener* instance = (NfcListener*)instance_;
    const uint8_t error = pn532_tg_set_data(
        nfc_get_pn532(instance->nfc), bit_buffer_get_data(tx_buffer), bit_buffer_get_size_bytes(tx_buffer));
    instance->tx_ready = true;
    return error == PN532_ERROR_NONE ? Iso14443_3aErrorNone : Iso14443_3aErrorCommunication;
}

Iso14443_3aError
    iso14443_3a_listener_send_standard_frame(Iso14443_3aListener* instance, const BitBuffer* tx_buffer) {
    return iso14443_3a_listener_tx(instance, tx_buffer);
}

static int32_t nfc_listener_worker(void* context) {
    NfcListener* instance = context;
    const Pn532* pn532 = nfc_get_pn532(instance->nfc);

    Pn532TargetConfig config;
    nfc_listener_build_config(instance, &config);

    uint8_t command[64];
    uint8_t initiator[264];
    size_t length = 0;
    uint8_t mode = 0;

    while(instance->running) {
        if(!pn532_tg_init_as_target(pn532, &config, &mode, initiator, sizeof(initiator), &length, 300)) {
            continue; /* no reader yet */
        }
        /* Activated. Serve APDUs until the reader leaves or the field drops. */
        for(;;) {
            if(!instance->running) break;
            uint8_t data[264];
            size_t data_length = 0;
            const uint8_t error =
                pn532_tg_get_data(pn532, data, sizeof(data), &data_length, 200);
            if(error == PN532_ERROR_RELEASED || error == PN532_ERROR_CARD_GONE ||
               error == PN532_ERROR_RF_FIELD) {
                instance->iso4a_event.type = Iso14443_4aListenerEventTypeFieldOff;
                instance->callback(instance->general_event, instance->context);
                break;
            }
            if(error != PN532_ERROR_NONE) {
                continue;
            }
            bit_buffer_copy_bytes(instance->rx, data, data_length);
            instance->tx_ready = false;
            instance->iso4a_event.type = Iso14443_4aListenerEventTypeReceivedData;
            const NfcCommand command_ret = instance->callback(instance->general_event, instance->context);
            if(command_ret == NfcCommandStop) {
                instance->running = false;
                break;
            }
        }
    }
    (void)command;
    return 0;
}

void nfc_listener_start(NfcListener* instance, NfcGenericCallback callback, void* context) {
    instance->callback = callback;
    instance->context = context;
    instance->running = true;
    nfc_config(instance->nfc, NfcModeListener, NfcTechIso14443a);
    const NfcPlatform* platform = nfc_platform_get();
    instance->thread = platform->thread_start("NfcListener", 8192, nfc_listener_worker, instance);
}

void nfc_listener_stop(NfcListener* instance) {
    if(!instance->running && !instance->thread) return;
    instance->running = false;
    if(instance->thread) {
        const NfcPlatform* platform = nfc_platform_get();
        platform->thread_join(instance->thread);
        instance->thread = NULL;
    }
}

NfcProtocol nfc_listener_get_protocol(const NfcListener* instance) {
    return instance->protocol;
}

const NfcDeviceData* nfc_listener_get_data(const NfcListener* instance, NfcProtocol protocol) {
    (void)protocol;
    return instance->data;
}
