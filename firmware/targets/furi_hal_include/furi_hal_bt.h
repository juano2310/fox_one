#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Bluetooth LE with one serial-over-GATT service (Nordic UART layout).
 * This is the only link to the phone, so it carries the whole user interface. */

/** Bytes written by the phone. Runs in the Bluetooth host task: copy and return. */
typedef void (*FuriHalBtSerialRxCallback)(const uint8_t* data, size_t length, void* context);

/** Link up or down. Runs in the Bluetooth host task. */
typedef void (*FuriHalBtStatusCallback)(bool connected, void* context);

void furi_hal_bt_set_callbacks(FuriHalBtSerialRxCallback rx, FuriHalBtStatusCallback status, void* context);

/** Start the stack and begin advertising under `device_name`. */
void furi_hal_bt_init(const char* device_name);

bool furi_hal_bt_is_connected(void);

/** The six-digit code a phone must enter to pair. 0 when the target has no pairing. */
uint32_t furi_hal_bt_get_passkey(void);

/**
 * Fast: an app is on the phone's screen, so every tap is a request, an answer
 * and a new view, and the connection interval is most of the delay the user
 * feels. Not fast: nothing is happening, save power. Kept across links.
 */
void furi_hal_bt_set_fast_link(bool fast);

/** Send bytes to the phone as notifications, split to fit the MTU. Blocks until queued. */
bool furi_hal_bt_serial_tx(const uint8_t* data, size_t length);

#ifdef __cplusplus
}
#endif
