#pragma once

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define FURI_HAL_NFC_UID_MAX 10

typedef struct {
    uint8_t atqa[2];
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

#ifdef __cplusplus
}
#endif
