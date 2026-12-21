#pragma once

/* Hardware abstraction layer. Applications and services include this and
 * never touch ESP-IDF drivers directly; a new board is a new directory under
 * targets/ that implements these headers. */

#include "furi_hal_bt.h"
#include "furi_hal_bus.h"
#include "furi_hal_h2.h"
#include "furi_hal_ibutton.h"
#include "furi_hal_infrared.h"
#include "furi_hal_light.h"
#include "furi_hal_nfc.h"
#include "furi_hal_power.h"
#include "furi_hal_rfid.h"
#include "furi_hal_sd.h"
#include "furi_hal_subghz.h"
#include "furi_hal_usb.h"
#include "furi_hal_usb_cdc.h"
#include "furi_hal_usb_hid.h"
#include "furi_hal_version.h"

#ifdef __cplusplus
extern "C" {
#endif

/** Bring up pins, buses and non-volatile storage. Call once, after furi_init(). */
void furi_hal_init(void);

#ifdef __cplusplus
}
#endif
