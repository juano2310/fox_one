#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <toolbox/bit_buffer.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * The NFC controller, with Flipper's API (lib/nfc/nfc.h) on top of the PN532.
 *
 * nfc_alloc takes the hardware (furi_hal_nfc_acquire semantics) and nfc_free
 * gives it back. Usually an application does not use the raw calls below but
 * a poller (nfc_poller.h), a scanner (nfc_scanner.h) or a listener
 * (nfc_listener.h) that runs on a worker thread and calls back with events.
 *
 * Differences from Flipper, all from the chip: the PN532 does the
 * anticollision itself (InListPassiveTarget), so a raw poller session
 * (nfc_start in poller mode) gets NfcEventTypePollerReady once a card has been
 * selected, and frames sent with nfc_poller_trx reach that card. Frame timing
 * (fdt, guard time) is up to the PN532: the setters are accepted and the frame
 * wait time becomes the PN532 timeout. Listener mode is in nfc_listener.h.
 */
typedef struct Nfc Nfc;

typedef enum {
    NfcEventTypeUserAbort,
    NfcEventTypeFieldOn,
    NfcEventTypeFieldOff,
    NfcEventTypeTxStart,
    NfcEventTypeTxEnd,
    NfcEventTypeRxStart,
    NfcEventTypeRxEnd,
    NfcEventTypeListenerActivated,
    NfcEventTypePollerReady,
} NfcEventType;

typedef struct {
    BitBuffer* buffer;
} NfcEventData;

typedef struct {
    NfcEventType type;
    NfcEventData data;
} NfcEvent;

typedef enum {
    NfcCommandContinue,
    NfcCommandReset,
    NfcCommandStop,
    NfcCommandSleep,
    NfcCommandHalt,
} NfcCommand;

typedef NfcCommand (*NfcEventCallback)(NfcEvent event, void* context);

typedef enum {
    NfcModePoller,
    NfcModeListener,
    NfcModeNum,
} NfcMode;

typedef enum {
    NfcTechIso14443a,
    NfcTechIso14443b,
    NfcTechIso15693,
    NfcTechFelica,
    NfcTechNum,
} NfcTech;

typedef enum {
    NfcErrorNone,
    NfcErrorInternal,
    NfcErrorTimeout,
    NfcErrorIncompleteFrame,
    NfcErrorDataFormat,
} NfcError;

Nfc* nfc_alloc(void);
void nfc_free(Nfc* instance);

/** NfcTechIso15693 is not available on the PN532 (nfc_start then reports nothing). */
void nfc_config(Nfc* instance, NfcMode mode, NfcTech tech);

/* Accepted for compatibility; the PN532 handles frame timing. */
void nfc_set_fdt_poll_fc(Nfc* instance, uint32_t fdt_poll_fc);
void nfc_set_fdt_listen_fc(Nfc* instance, uint32_t fdt_listen_fc);
void nfc_set_mask_receive_time_fc(Nfc* instance, uint32_t mask_rx_time_fc);
void nfc_set_fdt_poll_poll_us(Nfc* instance, uint32_t fdt_poll_poll_us);
void nfc_set_guard_time_us(Nfc* instance, uint32_t guard_time_us);

/** Start the worker for the configured mode; `callback` runs on it. */
void nfc_start(Nfc* instance, NfcEventCallback callback, void* context);
/** Stop the worker and wait for it. Not from the callback. */
void nfc_stop(Nfc* instance);

/**
 * Send a raw frame (no CRC added; parity by the chip) and receive one, waiting
 * `fwt` carrier cycles at least (rounded to the PN532 timeout steps).
 */
NfcError nfc_poller_trx(Nfc* instance, const BitBuffer* tx_buffer, BitBuffer* rx_buffer, uint32_t fwt);

/** Listener: answer the reader (from the listener callback). */
NfcError nfc_listener_tx(Nfc* instance, const BitBuffer* tx_buffer);

typedef enum {
    NfcIso14443aShortFrameSensReq,
    NfcIso14443aShortFrameAllReqa,
} NfcIso14443aShortFrame;

/** REQA or WUPA (7 bits); the ATQA comes back in `rx_buffer`. */
NfcError nfc_iso14443a_poller_trx_short_frame(
    Nfc* instance,
    NfcIso14443aShortFrame frame,
    BitBuffer* rx_buffer,
    uint32_t fwt);

/** Anticollision frame; only whole-byte frames on the PN532. */
NfcError nfc_iso14443a_poller_trx_sdd_frame(
    Nfc* instance,
    const BitBuffer* tx_buffer,
    BitBuffer* rx_buffer,
    uint32_t fwt);

/**
 * Frame with the parity bits given in `tx_buffer` (bit_buffer parity), e.g.
 * Crypto1 by the host; the answer's parity bits are in `rx_buffer`. Uses the
 * PN532 with parity off (bits in line). Needs validation on the board.
 */
NfcError nfc_iso14443a_poller_trx_custom_parity(
    Nfc* instance,
    const BitBuffer* tx_buffer,
    BitBuffer* rx_buffer,
    uint32_t fwt);

/* Not possible on the PN532: these return NfcErrorInternal. */
NfcError nfc_iso14443a_listener_tx_custom_parity(Nfc* instance, const BitBuffer* tx_buffer);
NfcError nfc_iso14443a_listener_set_col_res_data(
    Nfc* instance,
    uint8_t* uid,
    uint8_t uid_len,
    uint8_t* atqa,
    uint8_t sak);
NfcError nfc_felica_listener_set_sensf_res_data(
    Nfc* instance,
    const uint8_t* idm,
    const uint8_t idm_len,
    const uint8_t* pmm,
    const uint8_t pmm_len,
    const uint16_t sys_code);
NfcError nfc_iso15693_listener_tx_sof(Nfc* instance);

#ifdef __cplusplus
}
#endif
