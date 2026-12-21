#include "bt.h"

#include <furi_hal.h>

#define TAG "BtSrv"
#define BT_QUEUE_SIZE 8

struct Bt {
    BtSerialRxCallback rx;
    BtStatusCallback status;
    void* context;

    /* Apps' side. `mutex` guards the profile; `callback_mutex` (recursive, so a
     * callback may set the callback) the status callback and its calls. */
    FuriMutex* mutex;
    FuriMutex* callback_mutex;
    FuriMessageQueue* queue; /* FuriHalBtHidStatus, from the Bluetooth host task */
    FuriHalBleProfileBase* profile;
    BtStatusChangedCallback status_changed;
    void* status_changed_context;
};

static void bt_hal_rx(const uint8_t* data, size_t length, void* context) {
    Bt* bt = context;
    if(bt->rx) {
        bt->rx(data, length, bt->context);
    }
}

static void bt_hal_status(bool connected, void* context) {
    Bt* bt = context;
    FURI_LOG_I(TAG, "Phone %s", connected ? "linked" : "gone");
    if(bt->status) {
        bt->status(connected, bt->context);
    }
}

/* In the Bluetooth host task: hand over to the service's thread, which may block in an app's callback. */
static void bt_hal_hid_status(FuriHalBtHidStatus status, void* context) {
    Bt* bt = context;
    if(furi_message_queue_put(bt->queue, &status, 0) != FuriStatusOk) {
        FURI_LOG_W(TAG, "status queue full");
    }
}

static BtStatus bt_status_from_hal(FuriHalBtHidStatus status) {
    switch(status) {
    case FuriHalBtHidStatusAdvertising:
        return BtStatusAdvertising;
    case FuriHalBtHidStatusConnected:
        return BtStatusConnected;
    default:
        return BtStatusOff;
    }
}

void bt_set_serial_callbacks(Bt* bt, BtSerialRxCallback rx, BtStatusCallback status, void* context) {
    furi_check(bt);
    bt->context = context;
    bt->rx = rx;
    bt->status = status;
}

bool bt_is_connected(Bt* bt) {
    furi_check(bt);
    return furi_hal_bt_is_connected();
}

bool bt_serial_tx(Bt* bt, const uint8_t* data, size_t length) {
    furi_check(bt);
    return furi_hal_bt_serial_tx(data, length);
}

void bt_set_fast_link(Bt* bt, bool fast) {
    furi_check(bt);
    furi_hal_bt_set_fast_link(fast);
}

/* ---- Flipper's API ---- */

static void bt_profile_stop_locked(Bt* bt) {
    if(bt->profile) {
        FuriHalBleProfileBase* profile = bt->profile;
        bt->profile = NULL;
        profile->config->stop(profile);
        free(profile);
        FURI_LOG_I(TAG, "Profile stopped");
    }
}

FuriHalBleProfileBase* bt_profile_start(
    Bt* bt,
    const FuriHalBleProfileTemplate* profile_template,
    FuriHalBleProfileParams params) {
    furi_check(bt);
    furi_check(profile_template && profile_template->start && profile_template->stop);
    furi_mutex_acquire(bt->mutex, FuriWaitForever);
    bt_profile_stop_locked(bt);
    FuriHalBleProfileBase* profile = profile_template->start(params);
    if(profile) {
        furi_check(profile->config == profile_template);
        bt->profile = profile;
        FURI_LOG_I(TAG, "Profile started");
    } else {
        FURI_LOG_E(TAG, "Profile failed to start");
    }
    furi_mutex_release(bt->mutex);
    return profile;
}

bool bt_profile_restore_default(Bt* bt) {
    furi_check(bt);
    furi_mutex_acquire(bt->mutex, FuriWaitForever);
    bt_profile_stop_locked(bt);
    furi_mutex_release(bt->mutex);
    return true;
}

void bt_disconnect(Bt* bt) {
    furi_check(bt);
    furi_hal_bt_hid_disconnect();
}

void bt_set_status_changed_callback(Bt* bt, BtStatusChangedCallback callback, void* context) {
    furi_check(bt);
    furi_mutex_acquire(bt->callback_mutex, FuriWaitForever);
    bt->status_changed = callback;
    bt->status_changed_context = context;
    furi_mutex_release(bt->callback_mutex);
}

void bt_forget_bonded_devices(Bt* bt) {
    furi_check(bt);
    furi_hal_bt_hid_forget_hosts();
}

void bt_keys_storage_set_storage_path(Bt* bt, const char* keys_storage_path) {
    furi_check(bt);
    furi_check(keys_storage_path);
    FURI_LOG_D(TAG, "Keys stay in NVS, not in %s", keys_storage_path);
}

void bt_keys_storage_set_default_path(Bt* bt) {
    furi_check(bt);
}

void bt_app_closed(Bt* bt) {
    furi_check(bt);
    furi_mutex_acquire(bt->mutex, FuriWaitForever);
    if(bt->profile) {
        FURI_LOG_W(TAG, "The app left its profile running: stopping it");
        bt_profile_stop_locked(bt);
    }
    furi_mutex_release(bt->mutex);
    bt_set_status_changed_callback(bt, NULL, NULL);
}

int32_t bt_srv(void* p) {
    UNUSED(p);
    Bt* bt = calloc(1, sizeof(Bt));
    furi_check(bt);
    bt->mutex = furi_mutex_alloc(FuriMutexTypeNormal);
    bt->callback_mutex = furi_mutex_alloc(FuriMutexTypeRecursive);
    bt->queue = furi_message_queue_alloc(BT_QUEUE_SIZE, sizeof(FuriHalBtHidStatus));
    furi_hal_bt_set_callbacks(bt_hal_rx, bt_hal_status, bt);
    furi_hal_bt_hid_set_status_callback(bt_hal_hid_status, bt);
    furi_hal_bt_init(furi_hal_version_get_name());
    furi_record_create(RECORD_BT, bt);
    FURI_LOG_I(TAG, "Started");
    for(;;) {
        FuriHalBtHidStatus hal_status;
        if(furi_message_queue_get(bt->queue, &hal_status, FuriWaitForever) != FuriStatusOk) {
            continue;
        }
        const BtStatus status = bt_status_from_hal(hal_status);
        furi_mutex_acquire(bt->callback_mutex, FuriWaitForever);
        if(bt->status_changed) {
            bt->status_changed(status, bt->status_changed_context);
        }
        furi_mutex_release(bt->callback_mutex);
    }
    return 0;
}
