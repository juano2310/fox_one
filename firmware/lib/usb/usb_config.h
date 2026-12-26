#pragma once

/* Flipper's USB bookkeeping, without the hardware: which configuration apps
 * asked for, the configuration lock, and who holds the serial port. Both
 * targets' furi_hal_usb*.c use it, so the board and the host build agree.
 *
 * Fox One is always the same composite device (a serial port and a HID
 * keyboard, mouse and media-key interface), so a "configuration" here is only
 * what furi_hal_usb_get_config reports back; nothing re-enumerates. */

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    UsbConfigNone, /* furi_hal_usb_set_config(NULL, ...) */
    UsbConfigCdcSingle,
    UsbConfigCdcDual,
    UsbConfigHid,
    UsbConfigUnsupported, /* usb_hid_u2f, usb_ccid, or an interface an app defines */
} UsbConfig;

typedef struct {
    UsbConfig current;
    bool locked;
} UsbConfigState;

/** Unlocked, reporting the single serial port: Flipper's configuration at start. */
void usb_config_init(UsbConfigState* state);

/**
 * Flipper's furi_hal_usb_set_config rules: refused while locked. Fox One also
 * refuses a configuration its device does not have. On success `current`
 * becomes `config`.
 */
bool usb_config_set(UsbConfigState* state, UsbConfig config);

/* The serial port. Fox One has one: Flipper's interface numbers 0 (its CLI
 * port) and 1 (the second port of usb_cdc_dual) both name it. The console
 * (the firmware log) has it unless an app has set callbacks on either number. */

#define USB_SERIAL_IF_COUNT 2
#define USB_SERIAL_CONSOLE (-1)

typedef struct {
    bool claimed[USB_SERIAL_IF_COUNT];
    int8_t owner; /* the interface number whose callbacks get the port's events, or USB_SERIAL_CONSOLE */
} UsbSerialPort;

void usb_serial_init(UsbSerialPort* port);

/**
 * An app set (claim) or cleared (!claim) its callbacks on `if_num`. The latest
 * claim wins; when the owner lets go, the port goes to the other number if it
 * is still claimed, else back to the console. Returns the new owner.
 */
int8_t usb_serial_claim(UsbSerialPort* port, uint8_t if_num, bool claim);

#ifdef __cplusplus
}
#endif
