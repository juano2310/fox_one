#include "nfc_i.h"
#include "nfc_platform.h"

#include <stdlib.h>
#include <string.h>

/* Poll loop timing. The PN532 does the waiting inside each command, so this
 * is only the gap between activation attempts when no card is present. */
#define NFC_POLL_PERIOD_MS 100
#define NFC_LIST_TIMEOUT_MS 150
#define NFC_FRAME_CAPACITY 266

typedef enum {
    NfcStateIdle,
    NfcStateRunning,
    NfcStateStopRequested,
} NfcState;

struct Nfc {
    const NfcPlatform* platform;
    const Pn532* pn532;
    NfcMode mode;
    NfcTech tech;

    NfcEventCallback callback;
    void* context;

    NfcPlatformThread* thread;
    volatile NfcState state;

    BitBuffer* tx;
    BitBuffer* rx;

    bool has_target;
    uint8_t tg;
    Pn532TargetA target_a;
    Pn532TargetB target_b;
    Pn532TargetF target_f;
};

Nfc* nfc_alloc(void) {
    const NfcPlatform* platform = nfc_platform_get();
    if(!platform) return NULL;
    const Pn532* pn532 = platform->acquire();
    if(!pn532) return NULL;

    Nfc* instance = calloc(1, sizeof(Nfc));
    if(!instance) {
        platform->release();
        return NULL;
    }
    instance->platform = platform;
    instance->pn532 = pn532;
    instance->mode = NfcModePoller;
    instance->tech = NfcTechIso14443a;
    instance->state = NfcStateIdle;
    instance->tx = bit_buffer_alloc(NFC_FRAME_CAPACITY);
    instance->rx = bit_buffer_alloc(NFC_FRAME_CAPACITY);
    return instance;
}

void nfc_free(Nfc* instance) {
    if(!instance) return;
    if(instance->state != NfcStateIdle) {
        nfc_stop(instance);
    }
    bit_buffer_free(instance->tx);
    bit_buffer_free(instance->rx);
    instance->platform->release();
    free(instance);
}

void nfc_config(Nfc* instance, NfcMode mode, NfcTech tech) {
    instance->mode = mode;
    instance->tech = tech;
}

void nfc_set_fdt_poll_fc(Nfc* instance, uint32_t fdt_poll_fc) {
    (void)instance;
    (void)fdt_poll_fc;
}
void nfc_set_fdt_listen_fc(Nfc* instance, uint32_t fdt_listen_fc) {
    (void)instance;
    (void)fdt_listen_fc;
}
void nfc_set_mask_receive_time_fc(Nfc* instance, uint32_t mask_rx_time_fc) {
    (void)instance;
    (void)mask_rx_time_fc;
}
void nfc_set_fdt_poll_poll_us(Nfc* instance, uint32_t fdt_poll_poll_us) {
    (void)instance;
    (void)fdt_poll_poll_us;
}
void nfc_set_guard_time_us(Nfc* instance, uint32_t guard_time_us) {
    (void)instance;
    (void)guard_time_us;
}

/* ---- internal accessors ---- */

const Pn532* nfc_get_pn532(Nfc* instance) {
    return instance->pn532;
}
uint8_t nfc_get_tg(const Nfc* instance) {
    return instance->tg;
}
NfcMode nfc_get_mode(const Nfc* instance) {
    return instance->mode;
}
NfcTech nfc_get_tech(const Nfc* instance) {
    return instance->tech;
}
void nfc_set_target_a(Nfc* instance, const Pn532TargetA* target) {
    instance->target_a = *target;
    instance->tg = target->tg;
    instance->has_target = true;
}
const Pn532TargetA* nfc_get_target_a(const Nfc* instance) {
    return &instance->target_a;
}
void nfc_set_target_b(Nfc* instance, const Pn532TargetB* target) {
    instance->target_b = *target;
    instance->tg = target->tg;
    instance->has_target = true;
}
const Pn532TargetB* nfc_get_target_b(const Nfc* instance) {
    return &instance->target_b;
}
void nfc_set_target_f(Nfc* instance, const Pn532TargetF* target) {
    instance->target_f = *target;
    instance->tg = target->tg;
    instance->has_target = true;
}
const Pn532TargetF* nfc_get_target_f(const Nfc* instance) {
    return &instance->target_f;
}

uint8_t nfc_fwt_to_timeout(uint32_t fwt) {
    /* fwt is in carrier cycles (13.56 MHz): microseconds = fwt / 13.56. */
    const uint32_t us = fwt ? (fwt / 13 + 1) : 0;
    return pn532_timeout_code(us ? us : 100);
}

NfcError nfc_error_from_pn532(uint8_t pn532_error) {
    switch(pn532_error) {
    case PN532_ERROR_NONE:
        return NfcErrorNone;
    case PN532_ERROR_TIMEOUT:
    case PN532_ERROR_CARD_GONE:
    case PN532_ERROR_RF_FIELD:
        return NfcErrorTimeout;
    case PN532_ERROR_CRC:
    case PN532_ERROR_PARITY:
    case PN532_ERROR_FRAMING:
        return NfcErrorIncompleteFrame;
    case PN532_ERROR_BUFFER_SIZE:
    case PN532_ERROR_RF_BUFFER_OVERFLOW:
        return NfcErrorDataFormat;
    default:
        return NfcErrorInternal;
    }
}

/* ---- raw transceive ---- */

NfcError nfc_poller_trx(Nfc* instance, const BitBuffer* tx_buffer, BitBuffer* rx_buffer, uint32_t fwt) {
    const size_t tx_length = bit_buffer_get_size_bytes(tx_buffer);
    uint8_t response[NFC_FRAME_CAPACITY];
    size_t response_length = 0;
    pn532_rf_timeouts(instance->pn532, 0x0B, nfc_fwt_to_timeout(fwt));
    const uint8_t error = pn532_in_communicate_thru(
        instance->pn532,
        bit_buffer_get_data(tx_buffer),
        tx_length,
        response,
        sizeof(response),
        &response_length,
        300);
    if(error != PN532_ERROR_NONE) {
        return nfc_error_from_pn532(error);
    }
    bit_buffer_copy_bytes(rx_buffer, response, response_length);
    return NfcErrorNone;
}

NfcError nfc_iso14443a_poller_trx_short_frame(
    Nfc* instance,
    NfcIso14443aShortFrame frame,
    BitBuffer* rx_buffer,
    uint32_t fwt) {
    uint8_t response[8];
    size_t response_length = 0;
    const uint8_t byte = frame == NfcIso14443aShortFrameSensReq ? 0x26 : 0x52;
    pn532_set_crc(instance->pn532, false);
    pn532_set_tx_last_bits(instance->pn532, 7);
    const uint8_t error =
        pn532_in_communicate_thru(instance->pn532, &byte, 1, response, sizeof(response), &response_length, 100);
    pn532_set_tx_last_bits(instance->pn532, 0);
    pn532_set_crc(instance->pn532, true);
    (void)fwt;
    if(error != PN532_ERROR_NONE) return nfc_error_from_pn532(error);
    bit_buffer_copy_bytes(rx_buffer, response, response_length);
    return NfcErrorNone;
}

NfcError nfc_iso14443a_poller_trx_sdd_frame(
    Nfc* instance,
    const BitBuffer* tx_buffer,
    BitBuffer* rx_buffer,
    uint32_t fwt) {
    uint8_t response[NFC_FRAME_CAPACITY];
    size_t response_length = 0;
    pn532_set_crc(instance->pn532, false);
    const uint8_t error = pn532_in_communicate_thru(
        instance->pn532,
        bit_buffer_get_data(tx_buffer),
        bit_buffer_get_size_bytes(tx_buffer),
        response,
        sizeof(response),
        &response_length,
        100);
    pn532_set_crc(instance->pn532, true);
    (void)fwt;
    if(error != PN532_ERROR_NONE) return nfc_error_from_pn532(error);
    bit_buffer_copy_bytes(rx_buffer, response, response_length);
    return NfcErrorNone;
}

NfcError nfc_iso14443a_poller_trx_custom_parity(
    Nfc* instance,
    const BitBuffer* tx_buffer,
    BitBuffer* rx_buffer,
    uint32_t fwt) {
    uint8_t wrapped[NFC_FRAME_CAPACITY];
    const size_t count = bit_buffer_get_size_bytes(tx_buffer);
    uint8_t parity[NFC_FRAME_CAPACITY];
    const uint8_t* parity_bits = bit_buffer_get_parity(tx_buffer);
    for(size_t i = 0; i < count; i++) parity[i] = (parity_bits[i / 8] >> (i % 8)) & 1;
    const size_t bits = pn532_wrap_parity(bit_buffer_get_data(tx_buffer), parity, count, wrapped);
    const size_t wrapped_bytes = (bits + 7) / 8;

    pn532_set_crc(instance->pn532, false);
    pn532_set_parity(instance->pn532, false);
    pn532_set_tx_last_bits(instance->pn532, (uint8_t)(bits % 8));
    uint8_t response[NFC_FRAME_CAPACITY];
    size_t response_length = 0;
    const uint8_t error = pn532_in_communicate_thru(
        instance->pn532, wrapped, wrapped_bytes, response, sizeof(response), &response_length, 100);
    uint8_t rx_last = 0;
    pn532_get_rx_last_bits(instance->pn532, &rx_last);
    pn532_set_parity(instance->pn532, true);
    pn532_set_crc(instance->pn532, true);
    pn532_set_tx_last_bits(instance->pn532, 0);
    (void)fwt;
    if(error != PN532_ERROR_NONE) return nfc_error_from_pn532(error);
    const size_t response_bits = response_length * 8 - (rx_last ? 8 - rx_last : 0);
    uint8_t data[NFC_FRAME_CAPACITY];
    uint8_t data_parity[NFC_FRAME_CAPACITY];
    const size_t data_count = pn532_unwrap_parity(response, response_bits, data, data_parity);
    uint8_t packed[NFC_FRAME_CAPACITY];
    for(size_t i = 0; i < data_count; i++) {
        packed[2 * i] = data[i];
        packed[2 * i + 1] = data_parity[i];
    }
    bit_buffer_copy_bytes_with_parity(rx_buffer, packed, data_count * 9);
    return NfcErrorNone;
}

NfcError nfc_listener_tx(Nfc* instance, const BitBuffer* tx_buffer) {
    if(instance->mode != NfcModeListener) return NfcErrorInternal;
    const uint8_t error = pn532_tg_set_data(
        instance->pn532, bit_buffer_get_data(tx_buffer), bit_buffer_get_size_bytes(tx_buffer));
    return nfc_error_from_pn532(error);
}

/* Not possible on the PN532. */
NfcError nfc_iso14443a_listener_tx_custom_parity(Nfc* instance, const BitBuffer* tx_buffer) {
    (void)instance;
    (void)tx_buffer;
    return NfcErrorInternal;
}
NfcError nfc_iso14443a_listener_set_col_res_data(
    Nfc* instance,
    uint8_t* uid,
    uint8_t uid_len,
    uint8_t* atqa,
    uint8_t sak) {
    (void)instance;
    (void)uid;
    (void)uid_len;
    (void)atqa;
    (void)sak;
    return NfcErrorInternal;
}
NfcError nfc_felica_listener_set_sensf_res_data(
    Nfc* instance,
    const uint8_t* idm,
    const uint8_t idm_len,
    const uint8_t* pmm,
    const uint8_t pmm_len,
    const uint16_t sys_code) {
    (void)instance;
    (void)idm;
    (void)idm_len;
    (void)pmm;
    (void)pmm_len;
    (void)sys_code;
    return NfcErrorInternal;
}
NfcError nfc_iso15693_listener_tx_sof(Nfc* instance) {
    (void)instance;
    return NfcErrorInternal;
}

/* ---- worker ---- */

static void nfc_emit(Nfc* instance, NfcEventType type, NfcCommand* command) {
    NfcEvent event = {.type = type, .data = {.buffer = instance->rx}};
    *command = instance->callback(event, instance->context);
}

static int32_t nfc_poller_worker(void* context) {
    Nfc* instance = context;
    NfcCommand command = NfcCommandContinue;

    pn532_rf_field(instance->pn532, true);
    pn532_rf_retries(instance->pn532, 0xFF, 0x01, 0x02);

    while(instance->state == NfcStateRunning && command != NfcCommandStop) {
        nfc_emit(instance, NfcEventTypePollerReady, &command);
        if(command == NfcCommandReset) {
            pn532_in_release(instance->pn532, 0);
            instance->has_target = false;
        } else if(command == NfcCommandSleep || command == NfcCommandHalt) {
            pn532_in_release(instance->pn532, 0);
        }
        if(command == NfcCommandContinue && !instance->has_target) {
            instance->platform->delay_ms(NFC_POLL_PERIOD_MS);
        }
    }

    pn532_in_release(instance->pn532, 0);
    pn532_rf_field(instance->pn532, false);
    return 0;
}

static int32_t nfc_listener_worker(void* context) {
    Nfc* instance = context;
    NfcCommand command = NfcCommandContinue;
    /* The listener target is armed by nfc_listener (TgInitAsTarget); here we
     * only report activation so the protocol listener can run. */
    while(instance->state == NfcStateRunning && command != NfcCommandStop) {
        nfc_emit(instance, NfcEventTypeListenerActivated, &command);
        if(command == NfcCommandContinue) {
            instance->platform->delay_ms(NFC_POLL_PERIOD_MS);
        }
    }
    return 0;
}

void nfc_start(Nfc* instance, NfcEventCallback callback, void* context) {
    if(instance->state != NfcStateIdle) return;
    instance->callback = callback;
    instance->context = context;
    instance->has_target = false;
    instance->state = NfcStateRunning;
    int32_t (*body)(void*) = instance->mode == NfcModeListener ? nfc_listener_worker : nfc_poller_worker;
    instance->thread = instance->platform->thread_start("NfcWorker", 8192, body, instance);
}

void nfc_stop(Nfc* instance) {
    if(instance->state == NfcStateIdle) return;
    instance->state = NfcStateStopRequested;
    instance->platform->thread_join(instance->thread);
    instance->thread = NULL;
    instance->state = NfcStateIdle;
}
