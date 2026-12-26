#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <furi_ble/profile_interface.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Bluetooth LE with one serial-over-GATT service (Nordic UART layout): the
 * link to the phone, which carries the whole user interface.
 *
 * While an app runs the HID profile there is a second link, to a computer,
 * tablet or phone that uses Fox One as a keyboard and mouse (the "HID host"):
 * see the furi_hal_bt_hid_* functions below and docs/hardware/bluetooth.md.
 * The phone's link is never dropped for it. */

/** Bytes written by the phone. Runs in the Bluetooth host task: copy and return. */
typedef void (*FuriHalBtSerialRxCallback)(const uint8_t* data, size_t length, void* context);

/** Link up or down. Runs in the Bluetooth host task. */
typedef void (*FuriHalBtStatusCallback)(bool connected, void* context);

void furi_hal_bt_set_callbacks(FuriHalBtSerialRxCallback rx, FuriHalBtStatusCallback status, void* context);

/** Start the stack and begin advertising under `device_name`. */
void furi_hal_bt_init(const char* device_name);

bool furi_hal_bt_is_connected(void);

/** The six-digit code a phone must enter to pair. 0 when the target has no pairing.
 * HID hosts pair with the same code. */
uint32_t furi_hal_bt_get_passkey(void);

/**
 * Fast: an app is on the phone's screen, so every tap is a request, an answer
 * and a new view, and the connection interval is most of the delay the user
 * feels. Not fast: nothing is happening, save power. Kept across links.
 */
void furi_hal_bt_set_fast_link(bool fast);

/** Send bytes to the phone as notifications, split to fit the MTU. Blocks until queued. */
bool furi_hal_bt_serial_tx(const uint8_t* data, size_t length);

/* ---- Flipper's advertising calls ---- */

/** Flipper: "true if device is connected or advertising". Without the HID
 * profile that is always the case on Fox One (linked to the phone or
 * advertising for it), so true. With it: true while a HID host is linked or
 * Fox One advertises as a keyboard. */
bool furi_hal_bt_is_active(void);

/** Advertise as a keyboard while the HID profile runs and no HID host is
 * linked. Does nothing without the HID profile: the phone's advertising is
 * not the app's to change. */
void furi_hal_bt_start_advertising(void);

/** Stop advertising as a keyboard. Fox One still advertises for the phone
 * while the phone is away, so it can always come back. */
void furi_hal_bt_stop_advertising(void);

/* ---- HID host link (used by the HID profile, extra_profiles/hid_profile.h) ---- */

typedef enum {
    FuriHalBtHidStatusOff, /* no HID profile, or not advertising as a keyboard */
    FuriHalBtHidStatusAdvertising, /* waiting for a HID host */
    FuriHalBtHidStatusConnected, /* a HID host is linked, encrypted */
} FuriHalBtHidStatus;

/** Runs in the Bluetooth host task: post and return. */
typedef void (*FuriHalBtHidStatusCallback)(FuriHalBtHidStatus status, void* context);

void furi_hal_bt_hid_set_status_callback(FuriHalBtHidStatusCallback callback, void* context);

/** Add the HID, Device Information and Battery services (report map:
 * hid_report_descriptor from lib/hid) and advertise as a keyboard.
 * `name_prefix` (may be NULL) makes the name "<prefix> <device name>" while
 * the profile runs. True if the services are up. */
bool furi_hal_bt_hid_start(const char* name_prefix);

/** Disconnect the HID host, remove the services, restore the name. */
void furi_hal_bt_hid_stop(void);

bool furi_hal_bt_hid_is_started(void);
FuriHalBtHidStatus furi_hal_bt_hid_get_status(void);

/** Notify an input report (HidReportId; bytes without the report ID) to the
 * HID host only. False when no HID host is linked and listening. */
bool furi_hal_bt_hid_send_report(uint8_t report_id, const uint8_t* data, size_t size);

/** The keyboard LEDs the HID host last set (HidKeyboardLeds). */
uint8_t furi_hal_bt_hid_get_led_state(void);

/** Disconnect the HID host (never the phone) and wait up to a second for it to go. */
void furi_hal_bt_hid_disconnect(void);

/** Delete the bonds of every peer known to be a HID host, disconnecting it
 * if linked. The phone's bond is kept. */
void furi_hal_bt_hid_forget_hosts(void);

#ifdef __cplusplus
}
#endif
