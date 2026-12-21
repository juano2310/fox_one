#pragma once

#include <furi.h>
#include <furi_ble/profile_interface.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * The Bluetooth service: owns the radio. It offers one serial pipe to the
 * phone (the rpc service is its only user) and, for apps, Flipper's profile
 * API: bt_profile_start(bt, ble_profile_hid, ...) makes Fox One a Bluetooth
 * keyboard and mouse for a second device while the phone stays linked.
 * Apps include it as <bt/bt_service/bt.h>, as on Flipper.
 */
#define RECORD_BT "bt"

#ifndef FURI_WARN_UNUSED
#define FURI_WARN_UNUSED __attribute__((warn_unused_result))
#endif

typedef struct Bt Bt;

/* ---- The phone's serial link (rpc) ---- */

/** Both run in the Bluetooth host task: copy what you need and return. */
typedef void (*BtSerialRxCallback)(const uint8_t* data, size_t length, void* context);
typedef void (*BtStatusCallback)(bool connected, void* context);

void bt_set_serial_callbacks(Bt* bt, BtSerialRxCallback rx, BtStatusCallback status, void* context);
bool bt_is_connected(Bt* bt);
bool bt_serial_tx(Bt* bt, const uint8_t* data, size_t length);

/** Quick link timing while an application is open, a slower and cheaper one otherwise. */
void bt_set_fast_link(Bt* bt, bool fast);

/* ---- Flipper's API for apps (applications/services/bt/bt_service/bt.h) ----
 * Everything here is about the HID host's link: the phone's link is not the
 * app's to change. See docs/hardware/bluetooth.md. */

typedef enum {
    BtStatusUnavailable,
    BtStatusOff,
    BtStatusAdvertising,
    BtStatusConnected,
} BtStatus;

/** The HID host's link: Advertising while waiting for one, Connected once
 * one is linked and encrypted, Off otherwise. Called in the bt service's
 * thread. */
typedef void (*BtStatusChangedCallback)(BtStatus status, void* context);

/** Start a profile (stopping the one running, if any). Only ble_profile_hid
 * exists. Starts advertising as a keyboard. NULL on failure.
 * Unlike Flipper, the radio is not restarted and the phone stays linked. */
FURI_WARN_UNUSED FuriHalBleProfileBase* bt_profile_start(
    Bt* bt,
    const FuriHalBleProfileTemplate* profile_template,
    FuriHalBleProfileParams params);

/** Stop the running profile: disconnects the HID host and removes its
 * services. The default profile (the phone's link) never stopped. True. */
bool bt_profile_restore_default(Bt* bt);

/** Disconnect the HID host. Never the phone. */
void bt_disconnect(Bt* bt);

void bt_set_status_changed_callback(Bt* bt, BtStatusChangedCallback callback, void* context);

/** Forget the HID hosts Fox One has bonded with. The phone's bond is kept. */
void bt_forget_bonded_devices(Bt* bt);

/** Accepted and ignored: bonds live in non-volatile storage, kept apart from
 * the SD card, and HID hosts' bonds are told apart from the phone's there. */
void bt_keys_storage_set_storage_path(Bt* bt, const char* keys_storage_path);
void bt_keys_storage_set_default_path(Bt* bt);

/* ---- For the loader ---- */

/** An app has ended: if it left a profile running (or its status callback
 * set), stop it, so the HID service never outlives the app. */
void bt_app_closed(Bt* bt);

#ifdef __cplusplus
}
#endif
