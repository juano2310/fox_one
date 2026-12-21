#pragma once

/* Bluetooth keyboard, mouse and media keys: Flipper's
 * lib/ble_profile/extra_profiles/hid_profile.h, so ported apps compile
 * unchanged:
 *
 *     FuriHalBleProfileBase* hid = bt_profile_start(bt, ble_profile_hid, NULL);
 *     ble_profile_hid_kb_press(hid, HID_KEYBOARD_A | KEY_MOD_LEFT_SHIFT);
 *     ble_profile_hid_kb_release_all(hid);
 *     bt_profile_restore_default(bt);
 *
 * Key codes and modifiers are the ones in furi_hal_usb_hid.h. Reports go to
 * the HID host only, never to the phone. Each call returns true when its
 * report went out to a linked HID host; with none linked the state is still
 * kept (keys stay pressed) and the call returns false. */

#include <furi_ble/profile_interface.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Optional, passed to bt_profile_start as its params. */
typedef struct {
    /** The name becomes "<prefix> <device name>" while the profile runs. Under 8 characters. */
    const char* device_name_prefix;
    /** Accepted and ignored: the address is the phone's link's too, so it cannot change. */
    uint16_t mac_xor;
} BleProfileHidParams;

/** The HID keyboard, mouse and consumer control profile. */
extern const FuriHalBleProfileTemplate* ble_profile_hid;

bool ble_profile_hid_kb_press(FuriHalBleProfileBase* profile, uint16_t button);
bool ble_profile_hid_kb_release(FuriHalBleProfileBase* profile, uint16_t button);
bool ble_profile_hid_kb_release_all(FuriHalBleProfileBase* profile);

bool ble_profile_hid_consumer_key_press(FuriHalBleProfileBase* profile, uint16_t button);
bool ble_profile_hid_consumer_key_release(FuriHalBleProfileBase* profile, uint16_t button);
bool ble_profile_hid_consumer_key_release_all(FuriHalBleProfileBase* profile);

/** Relative movement, sent once. */
bool ble_profile_hid_mouse_move(FuriHalBleProfileBase* profile, int8_t dx, int8_t dy);
bool ble_profile_hid_mouse_press(FuriHalBleProfileBase* profile, uint8_t button);
bool ble_profile_hid_mouse_release(FuriHalBleProfileBase* profile, uint8_t button);
bool ble_profile_hid_mouse_release_all(FuriHalBleProfileBase* profile);
/** Wheel steps, sent once. */
bool ble_profile_hid_mouse_scroll(FuriHalBleProfileBase* profile, int8_t delta);

#ifdef __cplusplus
}
#endif
