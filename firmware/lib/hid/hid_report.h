#pragma once

/* What a HID keyboard, mouse and media-key device reports, independent of how
 * the reports travel (USB in furi_hal_usb_hid, Bluetooth in the HID profile).
 *
 * The press and release rules are Flipper's (furi_hal_usb_hid.h), so apps
 * ported from it behave the same: a keyboard "button" is a key usage in the
 * low byte and KEY_MOD_* bits in the high byte. */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "hid_usage.h"

#ifdef __cplusplus
extern "C" {
#endif

#define HID_KB_MAX_KEYS 6
#define HID_CONSUMER_MAX_KEYS 2

#define HID_KEYBOARD_NONE 0x00

/** Modifier bits, in the high byte of a keyboard button. */
enum HidKeyboardMods {
    KEY_MOD_LEFT_CTRL = (1 << 8),
    KEY_MOD_LEFT_SHIFT = (1 << 9),
    KEY_MOD_LEFT_ALT = (1 << 10),
    KEY_MOD_LEFT_GUI = (1 << 11),
    KEY_MOD_RIGHT_CTRL = (1 << 12),
    KEY_MOD_RIGHT_SHIFT = (1 << 13),
    KEY_MOD_RIGHT_ALT = (1 << 14),
    KEY_MOD_RIGHT_GUI = (1 << 15),
};

/** Keyboard LEDs the host reports (furi_hal_hid_get_led_state). */
enum HidKeyboardLeds {
    HID_KB_LED_NUM = (1 << 0),
    HID_KB_LED_CAPS = (1 << 1),
    HID_KB_LED_SCROLL = (1 << 2),
};

enum HidMouseButtons {
    HID_MOUSE_BTN_LEFT = (1 << 0),
    HID_MOUSE_BTN_RIGHT = (1 << 1),
    HID_MOUSE_BTN_WHEEL = (1 << 2),
};

/** Report IDs in hid_report_descriptor. */
typedef enum {
    HidReportIdKeyboard = 1,
    HidReportIdMouse = 2,
    HidReportIdConsumer = 3,
} HidReportId;

/** Bytes of each input report, without the report ID. */
#define HID_KEYBOARD_REPORT_SIZE 8
#define HID_MOUSE_REPORT_SIZE 4
#define HID_CONSUMER_REPORT_SIZE 4
#define HID_REPORT_MAX_SIZE 8

typedef struct {
    uint8_t mods;
    uint8_t keys[HID_KB_MAX_KEYS];
    uint8_t mouse_buttons;
    int8_t mouse_x;
    int8_t mouse_y;
    int8_t mouse_wheel;
    uint16_t consumer[HID_CONSUMER_MAX_KEYS];
    uint8_t leds; /* HidKeyboardLeds, as the host last set them */
} HidState;

/** Keyboard, mouse and consumer collections, with report IDs 1, 2 and 3. */
extern const uint8_t hid_report_descriptor[];
extern const size_t hid_report_descriptor_size;

void hid_state_reset(HidState* state);

/** Add a key and its modifiers. False if all six key slots are taken (the modifiers are still set). */
bool hid_keyboard_press(HidState* state, uint16_t button);
/** Remove a key and clear its modifiers. */
void hid_keyboard_release(HidState* state, uint16_t button);
void hid_keyboard_release_all(HidState* state);

void hid_mouse_press(HidState* state, uint8_t buttons);
void hid_mouse_release(HidState* state, uint8_t buttons);
void hid_mouse_release_all(HidState* state);
/** Set a relative movement; send the mouse report, then call hid_mouse_motion_sent. */
void hid_mouse_move(HidState* state, int8_t dx, int8_t dy);
void hid_mouse_scroll(HidState* state, int8_t delta);
/** Movement and scrolling are sent once: clear them after the report went out. */
void hid_mouse_motion_sent(HidState* state);

/** Add a consumer usage (HID_CONSUMER_*). False if both slots are taken. */
bool hid_consumer_press(HidState* state, uint16_t usage);
void hid_consumer_release(HidState* state, uint16_t usage);
void hid_consumer_release_all(HidState* state);

/** The input report `id` as sent on the wire, without the report ID. Returns its size, or 0. */
size_t hid_report_build(const HidState* state, HidReportId id, uint8_t* out, size_t max);

/** Apply the keyboard's output report (the host's LEDs). */
void hid_report_set_leds(HidState* state, const uint8_t* report, size_t size);

#ifdef __cplusplus
}
#endif
