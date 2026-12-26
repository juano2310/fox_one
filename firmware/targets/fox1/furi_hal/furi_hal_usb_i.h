#pragma once

/* Shared by furi_hal_usb.c, furi_hal_usb_cdc.c and furi_hal_usb_hid.c. */

#include <stdbool.h>

/* TinyUSB instance numbers: the device has one serial port and one HID interface. */
#define USB_CDC_PORT 0
#define USB_HID_INSTANCE 0

/** Called at the top of every TinyUSB callback, which all run in the USB task. */
void furi_hal_usb_mark_usb_task(void);
/** True in the USB task, where waiting for the USB task to send something would only time out. */
bool furi_hal_usb_in_usb_task(void);

/** Set up the HID state, before TinyUSB starts. */
void furi_hal_usb_hid_init(void);

/** Start the serial port and route the log to it, once TinyUSB is installed. */
void furi_hal_usb_cdc_init(void);

/* A host configured the device or woke it (true), or suspended, unplugged or
 * lost it (false). Called from the USB service thread, never from the USB task. */
void furi_hal_usb_cdc_on_connect(bool connected);
void furi_hal_usb_hid_on_connect(bool connected);
