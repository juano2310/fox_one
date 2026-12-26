#pragma once

/* USB keyboard, mouse and media keys. Names, signatures and behaviour follow
 * Flipper's furi_hal_usb_hid.h, so apps ported from it compile unchanged.
 *
 * Fox One is always a composite USB device (HID and a serial port), so there
 * is no configuration to switch to first: see furi_hal_usb.h. Reports can be
 * sent whenever a host has configured the device, whatever
 * furi_hal_usb_set_config was given.
 *
 * Each call sends one report and waits for the previous one to have gone out
 * (up to 50 ms; false if it has not, or if no host is connected). The state
 * callback runs in a thread of its own, never in an interrupt. A BIOS that
 * asks for the boot protocol gets the keyboard only; mouse and media-key
 * calls then return false, as on Flipper. */

#include <stdbool.h>
#include <stdint.h>

#include <hid/hid_report.h>

#ifdef __cplusplus
extern "C" {
#endif

#define HID_MANUF_PRODUCT_NAME_LEN 32

/* Consumer usages Flipper defines beyond the usage tables' names. */
#define HID_CONSUMER_BRIGHTNESS_INCREMENT 0x006F
#define HID_CONSUMER_BRIGHTNESS_DECREMENT 0x0070
#define HID_CONSUMER_FN_GLOBE 0x029D

/** The key, with modifiers, that types each ASCII character on a US layout. */
static const uint16_t hid_asciimap[] = {
    HID_KEYBOARD_NONE, HID_KEYBOARD_NONE, HID_KEYBOARD_NONE, HID_KEYBOARD_NONE, /* NUL SOH STX ETX */
    HID_KEYBOARD_NONE, HID_KEYBOARD_NONE, HID_KEYBOARD_NONE, HID_KEYBOARD_NONE, /* EOT ENQ ACK BEL */
    HID_KEYBOARD_DELETE, /* BS: Backspace */
    HID_KEYBOARD_TAB,    /* TAB */
    HID_KEYBOARD_RETURN, /* LF: Enter */
    HID_KEYBOARD_NONE, HID_KEYBOARD_NONE, HID_KEYBOARD_NONE, HID_KEYBOARD_NONE, HID_KEYBOARD_NONE, /* VT FF CR SO SI */
    HID_KEYBOARD_NONE, HID_KEYBOARD_NONE, HID_KEYBOARD_NONE, HID_KEYBOARD_NONE, /* DLE DC1 DC2 DC3 */
    HID_KEYBOARD_NONE, HID_KEYBOARD_NONE, HID_KEYBOARD_NONE, HID_KEYBOARD_NONE, /* DC4 NAK SYN ETB */
    HID_KEYBOARD_NONE, HID_KEYBOARD_NONE, HID_KEYBOARD_NONE, HID_KEYBOARD_NONE, /* CAN EM SUB ESC */
    HID_KEYBOARD_NONE, HID_KEYBOARD_NONE, HID_KEYBOARD_NONE, HID_KEYBOARD_NONE, /* FS GS RS US */
    HID_KEYBOARD_SPACEBAR,                        /* ' ' */
    HID_KEYBOARD_1 | KEY_MOD_LEFT_SHIFT,          /* ! */
    HID_KEYBOARD_APOSTROPHE | KEY_MOD_LEFT_SHIFT, /* " */
    HID_KEYBOARD_3 | KEY_MOD_LEFT_SHIFT,          /* # */
    HID_KEYBOARD_4 | KEY_MOD_LEFT_SHIFT,          /* $ */
    HID_KEYBOARD_5 | KEY_MOD_LEFT_SHIFT,          /* % */
    HID_KEYBOARD_7 | KEY_MOD_LEFT_SHIFT,          /* & */
    HID_KEYBOARD_APOSTROPHE,                      /* ' */
    HID_KEYBOARD_9 | KEY_MOD_LEFT_SHIFT,          /* ( */
    HID_KEYBOARD_0 | KEY_MOD_LEFT_SHIFT,          /* ) */
    HID_KEYBOARD_8 | KEY_MOD_LEFT_SHIFT,          /* * */
    HID_KEYBOARD_EQUAL_SIGN | KEY_MOD_LEFT_SHIFT, /* + */
    HID_KEYBOARD_COMMA,                           /* , */
    HID_KEYBOARD_MINUS,                           /* - */
    HID_KEYBOARD_DOT,                             /* . */
    HID_KEYBOARD_SLASH,                           /* / */
    HID_KEYBOARD_0, HID_KEYBOARD_1, HID_KEYBOARD_2, HID_KEYBOARD_3, HID_KEYBOARD_4,
    HID_KEYBOARD_5, HID_KEYBOARD_6, HID_KEYBOARD_7, HID_KEYBOARD_8, HID_KEYBOARD_9,
    HID_KEYBOARD_SEMICOLON | KEY_MOD_LEFT_SHIFT,  /* : */
    HID_KEYBOARD_SEMICOLON,                       /* ; */
    HID_KEYBOARD_COMMA | KEY_MOD_LEFT_SHIFT,      /* < */
    HID_KEYBOARD_EQUAL_SIGN,                      /* = */
    HID_KEYBOARD_DOT | KEY_MOD_LEFT_SHIFT,        /* > */
    HID_KEYBOARD_SLASH | KEY_MOD_LEFT_SHIFT,      /* ? */
    HID_KEYBOARD_2 | KEY_MOD_LEFT_SHIFT,          /* @ */
    HID_KEYBOARD_A | KEY_MOD_LEFT_SHIFT, HID_KEYBOARD_B | KEY_MOD_LEFT_SHIFT, HID_KEYBOARD_C | KEY_MOD_LEFT_SHIFT,
    HID_KEYBOARD_D | KEY_MOD_LEFT_SHIFT, HID_KEYBOARD_E | KEY_MOD_LEFT_SHIFT, HID_KEYBOARD_F | KEY_MOD_LEFT_SHIFT,
    HID_KEYBOARD_G | KEY_MOD_LEFT_SHIFT, HID_KEYBOARD_H | KEY_MOD_LEFT_SHIFT, HID_KEYBOARD_I | KEY_MOD_LEFT_SHIFT,
    HID_KEYBOARD_J | KEY_MOD_LEFT_SHIFT, HID_KEYBOARD_K | KEY_MOD_LEFT_SHIFT, HID_KEYBOARD_L | KEY_MOD_LEFT_SHIFT,
    HID_KEYBOARD_M | KEY_MOD_LEFT_SHIFT, HID_KEYBOARD_N | KEY_MOD_LEFT_SHIFT, HID_KEYBOARD_O | KEY_MOD_LEFT_SHIFT,
    HID_KEYBOARD_P | KEY_MOD_LEFT_SHIFT, HID_KEYBOARD_Q | KEY_MOD_LEFT_SHIFT, HID_KEYBOARD_R | KEY_MOD_LEFT_SHIFT,
    HID_KEYBOARD_S | KEY_MOD_LEFT_SHIFT, HID_KEYBOARD_T | KEY_MOD_LEFT_SHIFT, HID_KEYBOARD_U | KEY_MOD_LEFT_SHIFT,
    HID_KEYBOARD_V | KEY_MOD_LEFT_SHIFT, HID_KEYBOARD_W | KEY_MOD_LEFT_SHIFT, HID_KEYBOARD_X | KEY_MOD_LEFT_SHIFT,
    HID_KEYBOARD_Y | KEY_MOD_LEFT_SHIFT, HID_KEYBOARD_Z | KEY_MOD_LEFT_SHIFT,
    HID_KEYBOARD_OPEN_BRACKET,                    /* [ */
    HID_KEYBOARD_BACKSLASH,                       /* \ */
    HID_KEYBOARD_CLOSE_BRACKET,                   /* ] */
    HID_KEYBOARD_6 | KEY_MOD_LEFT_SHIFT,          /* ^ */
    HID_KEYBOARD_MINUS | KEY_MOD_LEFT_SHIFT,      /* _ */
    HID_KEYBOARD_GRAVE_ACCENT,                    /* ` */
    HID_KEYBOARD_A, HID_KEYBOARD_B, HID_KEYBOARD_C, HID_KEYBOARD_D, HID_KEYBOARD_E, HID_KEYBOARD_F,
    HID_KEYBOARD_G, HID_KEYBOARD_H, HID_KEYBOARD_I, HID_KEYBOARD_J, HID_KEYBOARD_K, HID_KEYBOARD_L,
    HID_KEYBOARD_M, HID_KEYBOARD_N, HID_KEYBOARD_O, HID_KEYBOARD_P, HID_KEYBOARD_Q, HID_KEYBOARD_R,
    HID_KEYBOARD_S, HID_KEYBOARD_T, HID_KEYBOARD_U, HID_KEYBOARD_V, HID_KEYBOARD_W, HID_KEYBOARD_X,
    HID_KEYBOARD_Y, HID_KEYBOARD_Z,
    HID_KEYBOARD_OPEN_BRACKET | KEY_MOD_LEFT_SHIFT,  /* { */
    HID_KEYBOARD_BACKSLASH | KEY_MOD_LEFT_SHIFT,     /* | */
    HID_KEYBOARD_CLOSE_BRACKET | KEY_MOD_LEFT_SHIFT, /* } */
    HID_KEYBOARD_GRAVE_ACCENT | KEY_MOD_LEFT_SHIFT,  /* ~ */
    HID_KEYBOARD_NONE,                               /* DEL */
};

#define HID_ASCII_TO_KEY(x) (((uint8_t)(x) < 128) ? (hid_asciimap[(uint8_t)(x)]) : HID_KEYBOARD_NONE)

/** Accepted for compatibility: Fox One's USB identity is fixed (see furi_hal_usb.h). */
typedef struct {
    uint32_t vid;
    uint32_t pid;
    char manuf[HID_MANUF_PRODUCT_NAME_LEN];
    char product[HID_MANUF_PRODUCT_NAME_LEN];
} FuriHalUsbHidConfig;

typedef void (*HidStateCallback)(bool state, void* context);

/** True while a host has configured the device. */
bool furi_hal_hid_is_connected(void);

/** The host's keyboard LEDs: HidKeyboardLeds bits. */
uint8_t furi_hal_hid_get_led_state(void);

/** Called with true when a host connects and false when it goes; NULL to stop. */
void furi_hal_hid_set_state_callback(HidStateCallback cb, void* ctx);

/** Press a key: a HID_KEYBOARD_* usage, with KEY_MOD_* bits for modifiers. */
bool furi_hal_hid_kb_press(uint16_t button);
bool furi_hal_hid_kb_release(uint16_t button);
bool furi_hal_hid_kb_release_all(void);

bool furi_hal_hid_mouse_move(int8_t dx, int8_t dy);
/** HidMouseButtons bits. */
bool furi_hal_hid_mouse_press(uint8_t button);
bool furi_hal_hid_mouse_release(uint8_t button);
bool furi_hal_hid_mouse_scroll(int8_t delta);

/** A HID_CONSUMER_* usage (volume, media keys). */
bool furi_hal_hid_consumer_key_press(uint16_t button);
bool furi_hal_hid_consumer_key_release(uint16_t button);
bool furi_hal_hid_consumer_key_release_all(void);

#ifdef __cplusplus
}
#endif
