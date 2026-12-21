#include <pthread.h>
#include <stdio.h>

#include <furi.h>
#include <furi_hal_usb_hid.h>

#include "furi_hal_usb_i.h"

/* USB keyboard, mouse and media keys on a PC: the same state and reports as on
 * the board (lib/hid); each report "sent" is logged as its bytes, without the
 * report ID, for example `USB HID keyboard 02 00 04 00 00 00 00 00`. */

#define TAG "FuriHalHid"

static pthread_mutex_t hid_lock = PTHREAD_MUTEX_INITIALIZER;
static HidState hid_state;
static bool hid_connected;
static HidStateCallback hid_callback;
static void* hid_callback_context;

static const char* hid_report_name(HidReportId id) {
    switch(id) {
    case HidReportIdKeyboard:
        return "keyboard";
    case HidReportIdMouse:
        return "mouse";
    case HidReportIdConsumer:
        return "consumer";
    }
    return "?";
}

/* Called with hid_lock held. */
static bool hid_send(HidReportId id) {
    if(!hid_connected) {
        return false;
    }
    uint8_t report[HID_REPORT_MAX_SIZE];
    const size_t size = hid_report_build(&hid_state, id, report, sizeof(report));
    char text[3 * HID_REPORT_MAX_SIZE + 1];
    size_t length = 0;
    for(size_t i = 0; i < size; i++) {
        length += (size_t)snprintf(text + length, sizeof(text) - length, i ? " %02X" : "%02X", report[i]);
    }
    text[length] = '\0';
    FURI_LOG_I(TAG, "USB HID %s %s", hid_report_name(id), text);
    return true;
}

void furi_hal_usb_hid_on_connect(bool connected) {
    pthread_mutex_lock(&hid_lock);
    const bool changed = hid_connected != connected;
    hid_connected = connected;
    const HidStateCallback callback = hid_callback;
    void* const context = hid_callback_context;
    pthread_mutex_unlock(&hid_lock);
    if(changed && callback) {
        callback(connected, context);
    }
}

bool furi_hal_hid_is_connected(void) {
    pthread_mutex_lock(&hid_lock);
    const bool connected = hid_connected;
    pthread_mutex_unlock(&hid_lock);
    return connected;
}

uint8_t furi_hal_hid_get_led_state(void) {
    return 0; /* the pretend computer never sets its keyboard LEDs */
}

void furi_hal_hid_set_state_callback(HidStateCallback cb, void* ctx) {
    pthread_mutex_lock(&hid_lock);
    const HidStateCallback previous = hid_callback;
    void* const previous_context = hid_callback_context;
    hid_callback = cb;
    hid_callback_context = ctx;
    const bool connected = hid_connected;
    pthread_mutex_unlock(&hid_lock);
    if(previous && connected) {
        previous(false, previous_context);
    }
    if(cb && connected) {
        cb(true, ctx);
    }
}

bool furi_hal_hid_kb_press(uint16_t button) {
    pthread_mutex_lock(&hid_lock);
    hid_keyboard_press(&hid_state, button);
    const bool sent = hid_send(HidReportIdKeyboard);
    pthread_mutex_unlock(&hid_lock);
    return sent;
}

bool furi_hal_hid_kb_release(uint16_t button) {
    pthread_mutex_lock(&hid_lock);
    hid_keyboard_release(&hid_state, button);
    const bool sent = hid_send(HidReportIdKeyboard);
    pthread_mutex_unlock(&hid_lock);
    return sent;
}

bool furi_hal_hid_kb_release_all(void) {
    pthread_mutex_lock(&hid_lock);
    hid_keyboard_release_all(&hid_state);
    const bool sent = hid_send(HidReportIdKeyboard);
    pthread_mutex_unlock(&hid_lock);
    return sent;
}

bool furi_hal_hid_mouse_move(int8_t dx, int8_t dy) {
    pthread_mutex_lock(&hid_lock);
    hid_mouse_move(&hid_state, dx, dy);
    const bool sent = hid_send(HidReportIdMouse);
    hid_mouse_motion_sent(&hid_state);
    pthread_mutex_unlock(&hid_lock);
    return sent;
}

bool furi_hal_hid_mouse_press(uint8_t button) {
    pthread_mutex_lock(&hid_lock);
    hid_mouse_press(&hid_state, button);
    const bool sent = hid_send(HidReportIdMouse);
    pthread_mutex_unlock(&hid_lock);
    return sent;
}

bool furi_hal_hid_mouse_release(uint8_t button) {
    pthread_mutex_lock(&hid_lock);
    hid_mouse_release(&hid_state, button);
    const bool sent = hid_send(HidReportIdMouse);
    pthread_mutex_unlock(&hid_lock);
    return sent;
}

bool furi_hal_hid_mouse_scroll(int8_t delta) {
    pthread_mutex_lock(&hid_lock);
    hid_mouse_scroll(&hid_state, delta);
    const bool sent = hid_send(HidReportIdMouse);
    hid_mouse_motion_sent(&hid_state);
    pthread_mutex_unlock(&hid_lock);
    return sent;
}

bool furi_hal_hid_consumer_key_press(uint16_t button) {
    pthread_mutex_lock(&hid_lock);
    hid_consumer_press(&hid_state, button);
    const bool sent = hid_send(HidReportIdConsumer);
    pthread_mutex_unlock(&hid_lock);
    return sent;
}

bool furi_hal_hid_consumer_key_release(uint16_t button) {
    pthread_mutex_lock(&hid_lock);
    hid_consumer_release(&hid_state, button);
    const bool sent = hid_send(HidReportIdConsumer);
    pthread_mutex_unlock(&hid_lock);
    return sent;
}

bool furi_hal_hid_consumer_key_release_all(void) {
    pthread_mutex_lock(&hid_lock);
    hid_consumer_release_all(&hid_state);
    const bool sent = hid_send(HidReportIdConsumer);
    pthread_mutex_unlock(&hid_lock);
    return sent;
}
