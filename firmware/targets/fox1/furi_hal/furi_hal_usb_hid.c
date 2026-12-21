#include <furi.h>
#include <furi_hal_usb_hid.h>

#include "freertos/FreeRTOS.h"
#include "furi_hal_usb_i.h"
#include "tinyusb.h"

/* Keyboard, mouse and media keys over USB: lib/hid keeps the state and builds
 * the reports (IDs 1 to 3 of hid_report_descriptor), TinyUSB sends them. */

#define TAG "FuriHalHid"

/* How long a report waits for the previous one to go out. The endpoint is
 * polled every 2 ms, so this only runs out when the host stopped polling. */
#define HID_SEND_TIMEOUT_MS 50

static struct {
    FuriMutex* mutex; /* the state, and one report on its way at a time */
    HidState state;
    volatile bool connected;
    HidStateCallback callback;
    void* callback_context;
} hid;

static portMUX_TYPE hid_lock = portMUX_INITIALIZER_UNLOCKED;

void furi_hal_usb_hid_init(void) {
    hid.mutex = furi_mutex_alloc(FuriMutexTypeNormal);
    hid_state_reset(&hid.state);
}

static void hid_lock_state(void) {
    furi_check(furi_mutex_acquire(hid.mutex, FuriWaitForever) == FuriStatusOk);
}

static void hid_unlock_state(void) {
    furi_mutex_release(hid.mutex);
}

/* Send report `id` from the current state. Called with the state locked. */
static bool hid_send(HidReportId id) {
    if(!hid.connected) {
        return false;
    }
    const bool boot = tud_hid_n_get_protocol(USB_HID_INSTANCE) == HID_PROTOCOL_BOOT;
    if(boot && id != HidReportIdKeyboard) {
        return false; /* a BIOS only takes the keyboard (as on Flipper) */
    }
    uint8_t report[HID_REPORT_MAX_SIZE];
    const size_t size = hid_report_build(&hid.state, id, report, sizeof(report));
    if(size == 0) {
        return false;
    }
    const bool can_wait = !furi_hal_usb_in_usb_task();
    const uint32_t start = furi_get_tick();
    while(!tud_hid_n_ready(USB_HID_INSTANCE)) {
        if(!can_wait || !hid.connected || furi_get_tick() - start >= HID_SEND_TIMEOUT_MS) {
            return false;
        }
        furi_delay_ms(1);
    }
    /* In the boot protocol the keyboard report goes without its ID. */
    return tud_hid_n_report(USB_HID_INSTANCE, boot ? 0 : id, report, (uint16_t)size);
}

void furi_hal_usb_hid_on_connect(bool connected) {
    if(connected == hid.connected) {
        return;
    }
    hid.connected = connected;
    taskENTER_CRITICAL(&hid_lock);
    const HidStateCallback callback = hid.callback;
    void* const context = hid.callback_context;
    taskEXIT_CRITICAL(&hid_lock);
    if(callback) {
        callback(connected, context);
    }
}

bool furi_hal_hid_is_connected(void) {
    return hid.connected;
}

uint8_t furi_hal_hid_get_led_state(void) {
    return hid.state.leds;
}

void furi_hal_hid_set_state_callback(HidStateCallback cb, void* ctx) {
    taskENTER_CRITICAL(&hid_lock);
    const HidStateCallback previous = hid.callback;
    void* const previous_context = hid.callback_context;
    taskEXIT_CRITICAL(&hid_lock);
    if(previous && hid.connected) {
        previous(false, previous_context);
    }
    taskENTER_CRITICAL(&hid_lock);
    hid.callback = cb;
    hid.callback_context = ctx;
    taskEXIT_CRITICAL(&hid_lock);
    if(cb && hid.connected) {
        cb(true, ctx);
    }
}

bool furi_hal_hid_kb_press(uint16_t button) {
    hid_lock_state();
    hid_keyboard_press(&hid.state, button); /* a seventh key is left out; the report still goes, as on Flipper */
    const bool sent = hid_send(HidReportIdKeyboard);
    hid_unlock_state();
    return sent;
}

bool furi_hal_hid_kb_release(uint16_t button) {
    hid_lock_state();
    hid_keyboard_release(&hid.state, button);
    const bool sent = hid_send(HidReportIdKeyboard);
    hid_unlock_state();
    return sent;
}

bool furi_hal_hid_kb_release_all(void) {
    hid_lock_state();
    hid_keyboard_release_all(&hid.state);
    const bool sent = hid_send(HidReportIdKeyboard);
    hid_unlock_state();
    return sent;
}

bool furi_hal_hid_mouse_move(int8_t dx, int8_t dy) {
    hid_lock_state();
    hid_mouse_move(&hid.state, dx, dy);
    const bool sent = hid_send(HidReportIdMouse);
    hid_mouse_motion_sent(&hid.state); /* a movement is sent once, or not at all */
    hid_unlock_state();
    return sent;
}

bool furi_hal_hid_mouse_press(uint8_t button) {
    hid_lock_state();
    hid_mouse_press(&hid.state, button);
    const bool sent = hid_send(HidReportIdMouse);
    hid_unlock_state();
    return sent;
}

bool furi_hal_hid_mouse_release(uint8_t button) {
    hid_lock_state();
    hid_mouse_release(&hid.state, button);
    const bool sent = hid_send(HidReportIdMouse);
    hid_unlock_state();
    return sent;
}

bool furi_hal_hid_mouse_scroll(int8_t delta) {
    hid_lock_state();
    hid_mouse_scroll(&hid.state, delta);
    const bool sent = hid_send(HidReportIdMouse);
    hid_mouse_motion_sent(&hid.state);
    hid_unlock_state();
    return sent;
}

bool furi_hal_hid_consumer_key_press(uint16_t button) {
    hid_lock_state();
    hid_consumer_press(&hid.state, button);
    const bool sent = hid_send(HidReportIdConsumer);
    hid_unlock_state();
    return sent;
}

bool furi_hal_hid_consumer_key_release(uint16_t button) {
    hid_lock_state();
    hid_consumer_release(&hid.state, button);
    const bool sent = hid_send(HidReportIdConsumer);
    hid_unlock_state();
    return sent;
}

bool furi_hal_hid_consumer_key_release_all(void) {
    hid_lock_state();
    hid_consumer_release_all(&hid.state);
    const bool sent = hid_send(HidReportIdConsumer);
    hid_unlock_state();
    return sent;
}

/* ---- TinyUSB callbacks (USB task). They never take the state mutex: an app
 * thread may hold it while it waits for this task to send a report. ---- */

uint8_t const* tud_hid_descriptor_report_cb(uint8_t instance) {
    UNUSED(instance);
    furi_hal_usb_mark_usb_task();
    return hid_report_descriptor;
}

uint16_t tud_hid_get_report_cb(
    uint8_t instance,
    uint8_t report_id,
    hid_report_type_t report_type,
    uint8_t* buffer,
    uint16_t reqlen) {
    UNUSED(instance);
    furi_hal_usb_mark_usb_task();
    if(report_type != HID_REPORT_TYPE_INPUT) {
        return 0;
    }
    if(report_id == 0) {
        report_id = HidReportIdKeyboard; /* boot protocol */
    }
    return (uint16_t)hid_report_build(&hid.state, (HidReportId)report_id, buffer, reqlen);
}

void tud_hid_set_report_cb(
    uint8_t instance,
    uint8_t report_id,
    hid_report_type_t report_type,
    uint8_t const* buffer,
    uint16_t bufsize) {
    UNUSED(instance);
    furi_hal_usb_mark_usb_task();
    /* The keyboard's LEDs. Report ID 0: the boot protocol, or a host that sent
     * the ID inside the data. */
    if(report_type != HID_REPORT_TYPE_OUTPUT && report_type != HID_REPORT_TYPE_INVALID) {
        return;
    }
    if(report_id == 0 && bufsize >= 2 && buffer[0] == HidReportIdKeyboard) {
        buffer++;
        bufsize--;
    } else if(report_id != 0 && report_id != HidReportIdKeyboard) {
        return;
    }
    hid_report_set_leds(&hid.state, buffer, bufsize);
}
