#include <stdio.h>

#include <furi.h>
#include <furi_hal.h>
#include <furi_hal_usb_hid.h>
#include <bt/bt_service/bt.h>
#include <extra_profiles/hid_profile.h>
#include <gui/gui.h>
#include <gui/modules/submenu.h>
#include <gui/view_dispatcher.h>

/* Bluetooth Keyboard: makes Fox One a Bluetooth keyboard and mouse for a
 * computer while the phone stays linked, using Flipper's API the way its
 * apps do (start, status callback, restore on exit). For trying pairing
 * with real computers, and for the host build's end-to-end test. */

#define TAG "BtHidApp"
#define BT_HID_HEADER_SIZE 64

typedef enum {
    BtHidItemType,
    BtHidItemPlayPause,
    BtHidItemMouse,
    BtHidItemForget,
} BtHidItem;

typedef enum {
    BtHidEventStatus = 100,
} BtHidEvent;

typedef struct {
    ViewDispatcher* view_dispatcher;
    Submenu* submenu;
    Bt* bt;
    FuriHalBleProfileBase* hid;
    volatile BtStatus status;
    char header[BT_HID_HEADER_SIZE];
} BtHidApp;

static uint32_t bt_hid_exit(void* context) {
    UNUSED(context);
    return VIEW_NONE;
}

/* In the bt service's thread: hand over to the app's. */
static void bt_hid_status_changed(BtStatus status, void* context) {
    BtHidApp* app = context;
    app->status = status;
    view_dispatcher_send_custom_event(app->view_dispatcher, BtHidEventStatus);
}

static void bt_hid_show_status(BtHidApp* app) {
    if(app->status == BtStatusConnected) {
        snprintf(app->header, sizeof(app->header), "Connected");
    } else if(furi_hal_bt_get_passkey() != 0) {
        snprintf(app->header, sizeof(app->header), "Pair a computer, code %06lu", (unsigned long)furi_hal_bt_get_passkey());
    } else {
        snprintf(app->header, sizeof(app->header), "Waiting for a computer");
    }
    submenu_set_header(app->submenu, app->header);
}

static void bt_hid_type(BtHidApp* app, const char* text) {
    for(const char* c = text; *c; c++) {
        const uint16_t key = hid_asciimap[(uint8_t)*c & 0x7F];
        ble_profile_hid_kb_press(app->hid, key);
        ble_profile_hid_kb_release(app->hid, key);
    }
    ble_profile_hid_kb_release_all(app->hid);
}

static void bt_hid_menu_callback(void* context, uint32_t index) {
    BtHidApp* app = context;
    switch(index) {
    case BtHidItemType:
        bt_hid_type(app, "Hi");
        break;
    case BtHidItemPlayPause:
        ble_profile_hid_consumer_key_press(app->hid, HID_CONSUMER_PLAY_PAUSE);
        ble_profile_hid_consumer_key_release(app->hid, HID_CONSUMER_PLAY_PAUSE);
        break;
    case BtHidItemMouse:
        ble_profile_hid_mouse_move(app->hid, 10, -5);
        ble_profile_hid_mouse_press(app->hid, HID_MOUSE_BTN_LEFT);
        ble_profile_hid_mouse_release(app->hid, HID_MOUSE_BTN_LEFT);
        ble_profile_hid_mouse_scroll(app->hid, -1);
        break;
    case BtHidItemForget:
        /* Flipper's "Remove pairing". */
        bt_disconnect(app->bt);
        furi_hal_bt_stop_advertising();
        bt_forget_bonded_devices(app->bt);
        furi_hal_bt_start_advertising();
        break;
    default:
        break;
    }
}

static bool bt_hid_custom_event(void* context, uint32_t event) {
    BtHidApp* app = context;
    if(event == BtHidEventStatus) {
        bt_hid_show_status(app);
        return true;
    }
    return false;
}

int32_t bt_hid_app(void* p) {
    UNUSED(p);
    BtHidApp* app = calloc(1, sizeof(BtHidApp));
    furi_check(app);
    Gui* gui = furi_record_open(RECORD_GUI);
    app->bt = furi_record_open(RECORD_BT);
    app->status = BtStatusOff;

    app->view_dispatcher = view_dispatcher_alloc();
    view_dispatcher_set_event_callback_context(app->view_dispatcher, app);
    view_dispatcher_set_custom_event_callback(app->view_dispatcher, bt_hid_custom_event);
    app->submenu = submenu_alloc();
    submenu_add_item(app->submenu, "Type \"Hi\"", BtHidItemType, bt_hid_menu_callback, app);
    submenu_add_item(app->submenu, "Play/Pause", BtHidItemPlayPause, bt_hid_menu_callback, app);
    submenu_add_item(app->submenu, "Move and click", BtHidItemMouse, bt_hid_menu_callback, app);
    submenu_add_item(app->submenu, "Forget computers", BtHidItemForget, bt_hid_menu_callback, app);
    view_set_previous_callback(submenu_get_view(app->submenu), bt_hid_exit);
    view_dispatcher_add_view(app->view_dispatcher, 0, submenu_get_view(app->submenu));

    /* As Flipper's HID apps start. */
    bt_disconnect(app->bt);
    furi_delay_ms(200);
    bt_keys_storage_set_storage_path(app->bt, "/ext/apps_data/bt_hid/.bt_hid.keys");
    app->hid = bt_profile_start(app->bt, ble_profile_hid, NULL);
    furi_check(app->hid);
    furi_hal_bt_start_advertising();
    bt_set_status_changed_callback(app->bt, bt_hid_status_changed, app);
    bt_hid_show_status(app);

    view_dispatcher_attach_to_gui(app->view_dispatcher, gui, ViewDispatcherTypeFullscreen);
    view_dispatcher_switch_to_view(app->view_dispatcher, 0);
    view_dispatcher_run(app->view_dispatcher);

    /* And as they end. */
    bt_set_status_changed_callback(app->bt, NULL, NULL);
    bt_disconnect(app->bt);
    furi_delay_ms(200);
    bt_keys_storage_set_default_path(app->bt);
    furi_check(bt_profile_restore_default(app->bt));

    view_dispatcher_remove_view(app->view_dispatcher, 0);
    submenu_free(app->submenu);
    view_dispatcher_free(app->view_dispatcher);
    furi_record_close(RECORD_BT);
    furi_record_close(RECORD_GUI);
    free(app);
    return 0;
}
