#include "bt.h"

#include <furi_hal.h>

#define TAG "BtSrv"

struct Bt {
    BtSerialRxCallback rx;
    BtStatusCallback status;
    void* context;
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

int32_t bt_srv(void* p) {
    UNUSED(p);
    Bt* bt = calloc(1, sizeof(Bt));
    furi_check(bt);
    furi_hal_bt_set_callbacks(bt_hal_rx, bt_hal_status, bt);
    furi_hal_bt_init(furi_hal_version_get_name());
    furi_record_create(RECORD_BT, bt);
    FURI_LOG_I(TAG, "Started");
    for(;;) {
        furi_delay_ms(60000);
    }
    return 0;
}
