#pragma once

/* Shared by the host build's furi_hal_usb*.c. */

#include <stdbool.h>

/* The simulated computer configured the device (true) or went away (false).
 * Called from the thread that simulates it, or from enable/disable/reinit. */
void furi_hal_usb_cdc_on_connect(bool connected);
void furi_hal_usb_hid_on_connect(bool connected);
