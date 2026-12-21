#pragma once

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 * NFC: an NXP PN532 on I2C. Two levels:
 *
 *  - furi_hal_nfc_start / poll_a / stop: the simple reader the built-in NFC
 *    application uses.
 *  - The Flipper names (furi_hal_nfc_init, acquire, release, field detection,
 *    low power...), so ported applications build. The protocol work itself is
 *    done by lib/nfc (nfc_alloc, nfc_poller_*...), which reaches the chip
 *    through furi_hal_nfc_init's registration, not through this header.
 *
 * The ST25R3916 frame-level calls of Flipper (furi_hal_nfc_poller_tx/rx,
 * timers, events) have no PN532 equivalent and are not declared: see
 * docs/hardware/nfc.md.
 */

#define FURI_HAL_NFC_UID_MAX 10

#define FURI_HAL_NFC_CARRIER_HZ (13560000UL)

typedef struct {
    uint8_t atqa[2]; /* MSB first, as shown: 00 44 for an NTAG */
    uint8_t sak;
    uint8_t uid[FURI_HAL_NFC_UID_MAX];
    uint8_t uid_length;
} FuriHalNfcTargetA;

/** Take the NFC controller out of reset and configure it. Returns false if it does not answer. */
bool furi_hal_nfc_start(void);

/** Put the NFC controller back into power-down. */
void furi_hal_nfc_stop(void);

/** Controller firmware version, e.g. 1 and 6 for "1.6". */
bool furi_hal_nfc_get_version(uint8_t* ic, uint8_t* major, uint8_t* minor);

/** Wait up to `timeout_ms` for an ISO 14443-A card and read its identifiers. */
bool furi_hal_nfc_poll_a(FuriHalNfcTargetA* target, uint32_t timeout_ms);

/* ---- Flipper-compatible ---- */

typedef enum {
    FuriHalNfcErrorNone,
    FuriHalNfcErrorBusy,
    FuriHalNfcErrorCommunication,
    FuriHalNfcErrorOscillator,
    FuriHalNfcErrorCommunicationTimeout,
    FuriHalNfcErrorBufferOverflow,
    FuriHalNfcErrorIncompleteFrame,
    FuriHalNfcErrorDataFormat,
} FuriHalNfcError;

typedef enum {
    FuriHalNfcModePoller,
    FuriHalNfcModeListener,
    FuriHalNfcModeNum,
} FuriHalNfcMode;

typedef enum {
    FuriHalNfcTechIso14443a,
    FuriHalNfcTechIso14443b,
    FuriHalNfcTechIso15693,
    FuriHalNfcTechFelica,
    FuriHalNfcTechNum,
    FuriHalNfcTechInvalid,
} FuriHalNfcTech;

/** Called by furi_hal_init: sets up the lock and hands the chip to lib/nfc. */
FuriHalNfcError furi_hal_nfc_init(void);

/** FuriHalNfcErrorNone if the PN532 answers (it is powered up for the check if idle). */
FuriHalNfcError furi_hal_nfc_is_hal_ready(void);

/**
 * Take the NFC hardware for this thread and power the PN532 up. Busy if
 * someone else holds it (an Nfc instance holds it from nfc_alloc to nfc_free).
 */
FuriHalNfcError furi_hal_nfc_acquire(void);
/** Give it back; the PN532 goes to power-down. */
FuriHalNfcError furi_hal_nfc_release(void);

/** Field off (the PN532 stays powered: its power-down would need a wake-up). */
FuriHalNfcError furi_hal_nfc_low_power_mode_start(void);
FuriHalNfcError furi_hal_nfc_low_power_mode_stop(void);

/** Only FuriHalNfcTechIso14443a/b and Felica exist on the PN532; ISO 15693 is FuriHalNfcErrorCommunication. */
FuriHalNfcError furi_hal_nfc_set_mode(FuriHalNfcMode mode, FuriHalNfcTech tech);
FuriHalNfcError furi_hal_nfc_reset_mode(void);

/**
 * External field detection: our field off, then the CIU's RFOn status bit
 * (a reader nearby). Needs validation on the board.
 */
FuriHalNfcError furi_hal_nfc_field_detect_start(void);
FuriHalNfcError furi_hal_nfc_field_detect_stop(void);
bool furi_hal_nfc_field_is_present(void);

/** Our field on, for a poller. */
FuriHalNfcError furi_hal_nfc_poller_field_on(void);

#ifdef __cplusplus
}
#endif
