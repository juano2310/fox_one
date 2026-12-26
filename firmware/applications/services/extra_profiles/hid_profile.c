#include "hid_profile.h"

#include <stddef.h>

#include <furi.h>
#include <furi_hal_bt.h>
#include <hid/hid_report.h>

/* The report state and its press and release rules are lib/hid's (shared
 * with USB); the HAL carries the reports to the HID host. */

#define TAG "BleHid"

typedef struct {
    FuriHalBleProfileBase base;
    FuriMutex* mutex;
    HidState state;
} BleProfileHid;
_Static_assert(offsetof(BleProfileHid, base) == 0, "the base comes first");

static FuriHalBleProfileBase* ble_profile_hid_start(FuriHalBleProfileParams profile_params) {
    const BleProfileHidParams* params = profile_params;
    BleProfileHid* profile = calloc(1, sizeof(BleProfileHid));
    furi_check(profile);
    profile->base.config = ble_profile_hid;
    hid_state_reset(&profile->state);
    if(!furi_hal_bt_hid_start(params ? params->device_name_prefix : NULL)) {
        free(profile);
        return NULL;
    }
    profile->mutex = furi_mutex_alloc(FuriMutexTypeNormal);
    return &profile->base;
}

static void ble_profile_hid_stop(FuriHalBleProfileBase* base) {
    furi_check(base);
    furi_check(base->config == ble_profile_hid);
    BleProfileHid* profile = (BleProfileHid*)base;
    furi_hal_bt_hid_stop();
    furi_mutex_free(profile->mutex);
    profile->mutex = NULL;
}

static BleProfileHid* ble_profile_hid_lock(FuriHalBleProfileBase* base) {
    furi_check(base);
    furi_check(base->config == ble_profile_hid);
    BleProfileHid* profile = (BleProfileHid*)base;
    furi_mutex_acquire(profile->mutex, FuriWaitForever);
    return profile;
}

/* Send report `id` from the current state, then let go of the profile. */
static bool ble_profile_hid_send_unlock(BleProfileHid* profile, HidReportId id) {
    uint8_t report[HID_REPORT_MAX_SIZE];
    const size_t size = hid_report_build(&profile->state, id, report, sizeof(report));
    const bool sent = furi_hal_bt_hid_send_report(id, report, size);
    if(id == HidReportIdMouse) {
        hid_mouse_motion_sent(&profile->state);
    }
    furi_mutex_release(profile->mutex);
    return sent;
}

bool ble_profile_hid_kb_press(FuriHalBleProfileBase* base, uint16_t button) {
    BleProfileHid* profile = ble_profile_hid_lock(base);
    hid_keyboard_press(&profile->state, button);
    return ble_profile_hid_send_unlock(profile, HidReportIdKeyboard);
}

bool ble_profile_hid_kb_release(FuriHalBleProfileBase* base, uint16_t button) {
    BleProfileHid* profile = ble_profile_hid_lock(base);
    hid_keyboard_release(&profile->state, button);
    return ble_profile_hid_send_unlock(profile, HidReportIdKeyboard);
}

bool ble_profile_hid_kb_release_all(FuriHalBleProfileBase* base) {
    BleProfileHid* profile = ble_profile_hid_lock(base);
    hid_keyboard_release_all(&profile->state);
    return ble_profile_hid_send_unlock(profile, HidReportIdKeyboard);
}

bool ble_profile_hid_consumer_key_press(FuriHalBleProfileBase* base, uint16_t button) {
    BleProfileHid* profile = ble_profile_hid_lock(base);
    hid_consumer_press(&profile->state, button);
    return ble_profile_hid_send_unlock(profile, HidReportIdConsumer);
}

bool ble_profile_hid_consumer_key_release(FuriHalBleProfileBase* base, uint16_t button) {
    BleProfileHid* profile = ble_profile_hid_lock(base);
    hid_consumer_release(&profile->state, button);
    return ble_profile_hid_send_unlock(profile, HidReportIdConsumer);
}

bool ble_profile_hid_consumer_key_release_all(FuriHalBleProfileBase* base) {
    BleProfileHid* profile = ble_profile_hid_lock(base);
    hid_consumer_release_all(&profile->state);
    return ble_profile_hid_send_unlock(profile, HidReportIdConsumer);
}

bool ble_profile_hid_mouse_move(FuriHalBleProfileBase* base, int8_t dx, int8_t dy) {
    BleProfileHid* profile = ble_profile_hid_lock(base);
    hid_mouse_move(&profile->state, dx, dy);
    return ble_profile_hid_send_unlock(profile, HidReportIdMouse);
}

bool ble_profile_hid_mouse_press(FuriHalBleProfileBase* base, uint8_t button) {
    BleProfileHid* profile = ble_profile_hid_lock(base);
    hid_mouse_press(&profile->state, button);
    return ble_profile_hid_send_unlock(profile, HidReportIdMouse);
}

bool ble_profile_hid_mouse_release(FuriHalBleProfileBase* base, uint8_t button) {
    BleProfileHid* profile = ble_profile_hid_lock(base);
    hid_mouse_release(&profile->state, button);
    return ble_profile_hid_send_unlock(profile, HidReportIdMouse);
}

bool ble_profile_hid_mouse_release_all(FuriHalBleProfileBase* base) {
    BleProfileHid* profile = ble_profile_hid_lock(base);
    hid_mouse_release_all(&profile->state);
    return ble_profile_hid_send_unlock(profile, HidReportIdMouse);
}

bool ble_profile_hid_mouse_scroll(FuriHalBleProfileBase* base, int8_t delta) {
    BleProfileHid* profile = ble_profile_hid_lock(base);
    hid_mouse_scroll(&profile->state, delta);
    return ble_profile_hid_send_unlock(profile, HidReportIdMouse);
}

static const FuriHalBleProfileTemplate profile_callbacks = {
    .start = ble_profile_hid_start,
    .stop = ble_profile_hid_stop,
    .get_gap_config = NULL,
};

const FuriHalBleProfileTemplate* ble_profile_hid = &profile_callbacks;
