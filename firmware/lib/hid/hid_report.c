#include "hid_report.h"

#include <string.h>

/* Keyboard (ID 1): 8 modifier bits, a reserved byte, six key slots, and the
 * five LEDs as an output report. Mouse (ID 2): three buttons, X, Y and wheel,
 * relative. Consumer (ID 3): two 16-bit usage slots. */
const uint8_t hid_report_descriptor[] = {
    0x05, 0x01, /* Usage Page (Generic Desktop) */
    0x09, 0x06, /* Usage (Keyboard) */
    0xA1, 0x01, /* Collection (Application) */
    0x85, HidReportIdKeyboard,
    0x05, 0x07, /*   Usage Page (Keyboard) */
    0x19, 0xE0, /*   Usage Minimum (Left Control) */
    0x29, 0xE7, /*   Usage Maximum (Right GUI) */
    0x15, 0x00, 0x25, 0x01, 0x75, 0x01, 0x95, 0x08,
    0x81, 0x02, /*   Input (Data, Variable, Absolute): modifiers */
    0x75, 0x08, 0x95, 0x01,
    0x81, 0x01, /*   Input (Constant): reserved */
    0x05, 0x08, /*   Usage Page (LEDs) */
    0x19, 0x01, 0x29, 0x05, 0x75, 0x01, 0x95, 0x05,
    0x91, 0x02, /*   Output (Data, Variable, Absolute): LEDs */
    0x75, 0x03, 0x95, 0x01,
    0x91, 0x01, /*   Output (Constant): padding */
    0x05, 0x07, /*   Usage Page (Keyboard) */
    0x19, 0x00, 0x2A, 0xFF, 0x00, 0x15, 0x00, 0x26, 0xFF, 0x00, 0x75, 0x08, 0x95, HID_KB_MAX_KEYS,
    0x81, 0x00, /*   Input (Data, Array): keys */
    0xC0,       /* End Collection */

    0x05, 0x01, /* Usage Page (Generic Desktop) */
    0x09, 0x02, /* Usage (Mouse) */
    0xA1, 0x01, /* Collection (Application) */
    0x85, HidReportIdMouse,
    0x09, 0x01, /*   Usage (Pointer) */
    0xA1, 0x00, /*   Collection (Physical) */
    0x05, 0x09, /*     Usage Page (Buttons) */
    0x19, 0x01, 0x29, 0x03, 0x15, 0x00, 0x25, 0x01, 0x75, 0x01, 0x95, 0x03,
    0x81, 0x02, /*     Input (Data, Variable, Absolute): buttons */
    0x75, 0x05, 0x95, 0x01,
    0x81, 0x01, /*     Input (Constant): padding */
    0x05, 0x01, /*     Usage Page (Generic Desktop) */
    0x09, 0x30, 0x09, 0x31, 0x09, 0x38, /* Usages X, Y, Wheel */
    0x15, 0x81, 0x25, 0x7F, 0x75, 0x08, 0x95, 0x03,
    0x81, 0x06, /*     Input (Data, Variable, Relative) */
    0xC0,       /*   End Collection */
    0xC0,       /* End Collection */

    0x05, 0x0C, /* Usage Page (Consumer) */
    0x09, 0x01, /* Usage (Consumer Control) */
    0xA1, 0x01, /* Collection (Application) */
    0x85, HidReportIdConsumer,
    0x19, 0x00, 0x2A, 0xFF, 0x03, 0x15, 0x00, 0x26, 0xFF, 0x03, 0x75, 0x10, 0x95, HID_CONSUMER_MAX_KEYS,
    0x81, 0x00, /*   Input (Data, Array) */
    0xC0,       /* End Collection */
};
const size_t hid_report_descriptor_size = sizeof(hid_report_descriptor);

void hid_state_reset(HidState* state) {
    memset(state, 0, sizeof(*state));
}

bool hid_keyboard_press(HidState* state, uint16_t button) {
    state->mods |= (uint8_t)(button >> 8);
    const uint8_t key = button & 0xFF;
    if(key == HID_KEYBOARD_NONE) {
        return true;
    }
    for(size_t i = 0; i < HID_KB_MAX_KEYS; i++) {
        if(state->keys[i] == key) {
            return true;
        }
    }
    for(size_t i = 0; i < HID_KB_MAX_KEYS; i++) {
        if(state->keys[i] == HID_KEYBOARD_NONE) {
            state->keys[i] = key;
            return true;
        }
    }
    return false;
}

void hid_keyboard_release(HidState* state, uint16_t button) {
    state->mods &= (uint8_t)~(button >> 8);
    const uint8_t key = button & 0xFF;
    if(key == HID_KEYBOARD_NONE) {
        return;
    }
    for(size_t i = 0; i < HID_KB_MAX_KEYS; i++) {
        if(state->keys[i] == key) {
            state->keys[i] = HID_KEYBOARD_NONE;
        }
    }
}

void hid_keyboard_release_all(HidState* state) {
    state->mods = 0;
    memset(state->keys, 0, sizeof(state->keys));
}

void hid_mouse_press(HidState* state, uint8_t buttons) {
    state->mouse_buttons |= buttons;
}

void hid_mouse_release(HidState* state, uint8_t buttons) {
    state->mouse_buttons &= (uint8_t)~buttons;
}

void hid_mouse_release_all(HidState* state) {
    state->mouse_buttons = 0;
}

void hid_mouse_move(HidState* state, int8_t dx, int8_t dy) {
    state->mouse_x = dx;
    state->mouse_y = dy;
}

void hid_mouse_scroll(HidState* state, int8_t delta) {
    state->mouse_wheel = delta;
}

void hid_mouse_motion_sent(HidState* state) {
    state->mouse_x = 0;
    state->mouse_y = 0;
    state->mouse_wheel = 0;
}

bool hid_consumer_press(HidState* state, uint16_t usage) {
    if(usage == 0) {
        return true;
    }
    for(size_t i = 0; i < HID_CONSUMER_MAX_KEYS; i++) {
        if(state->consumer[i] == usage) {
            return true;
        }
    }
    for(size_t i = 0; i < HID_CONSUMER_MAX_KEYS; i++) {
        if(state->consumer[i] == 0) {
            state->consumer[i] = usage;
            return true;
        }
    }
    return false;
}

void hid_consumer_release(HidState* state, uint16_t usage) {
    for(size_t i = 0; i < HID_CONSUMER_MAX_KEYS; i++) {
        if(state->consumer[i] == usage) {
            state->consumer[i] = 0;
        }
    }
}

void hid_consumer_release_all(HidState* state) {
    memset(state->consumer, 0, sizeof(state->consumer));
}

size_t hid_report_build(const HidState* state, HidReportId id, uint8_t* out, size_t max) {
    switch(id) {
    case HidReportIdKeyboard:
        if(max < HID_KEYBOARD_REPORT_SIZE) {
            return 0;
        }
        out[0] = state->mods;
        out[1] = 0;
        memcpy(&out[2], state->keys, HID_KB_MAX_KEYS);
        return HID_KEYBOARD_REPORT_SIZE;
    case HidReportIdMouse:
        if(max < HID_MOUSE_REPORT_SIZE) {
            return 0;
        }
        out[0] = state->mouse_buttons;
        out[1] = (uint8_t)state->mouse_x;
        out[2] = (uint8_t)state->mouse_y;
        out[3] = (uint8_t)state->mouse_wheel;
        return HID_MOUSE_REPORT_SIZE;
    case HidReportIdConsumer:
        if(max < HID_CONSUMER_REPORT_SIZE) {
            return 0;
        }
        for(size_t i = 0; i < HID_CONSUMER_MAX_KEYS; i++) {
            out[2 * i] = state->consumer[i] & 0xFF;
            out[2 * i + 1] = state->consumer[i] >> 8;
        }
        return HID_CONSUMER_REPORT_SIZE;
    }
    return 0;
}

void hid_report_set_leds(HidState* state, const uint8_t* report, size_t size) {
    if(size >= 1) {
        state->leds = report[0] & (HID_KB_LED_NUM | HID_KB_LED_CAPS | HID_KB_LED_SCROLL);
    }
}
