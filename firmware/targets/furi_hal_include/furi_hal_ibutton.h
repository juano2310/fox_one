#pragma once

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 * iButton contacts: one 1-Wire line (open drain, external pull-up).
 *
 * Flipper's furi_hal_ibutton API, the parts that fit: init and the pin
 * functions. Flipper's timer emulation (emulate_start/set_next/stop, for the
 * Cyfral and Metakom analogue keys) is not provided.
 */

void furi_hal_ibutton_init(void);
/** The line as an open-drain output, released. */
void furi_hal_ibutton_pin_configure(void);
/** Back to a plain input. */
void furi_hal_ibutton_pin_reset(void);
/** false pulls the line low, true releases it. */
void furi_hal_ibutton_pin_write(const bool state);

/* ---- Fox One additions ---- */

/** The line's level. */
bool furi_hal_ibutton_pin_read(void);

/**
 * Read the 8-byte ROM of a 1-Wire key (DS1990A and compatibles) touching the
 * contacts. Returns false if no key answered or the CRC did not match.
 */
bool furi_hal_ibutton_read_rom(uint8_t rom[8]);

/* 1-Wire master, standard speed. The time-critical part of each call runs
 * with interrupts off (tens of microseconds). */

/** Reset pulse; true if a device answered with a presence pulse. */
bool furi_hal_ibutton_onewire_reset(void);
void furi_hal_ibutton_onewire_write_bit(bool bit);
bool furi_hal_ibutton_onewire_read_bit(void);

/* 1-Wire slave support (lib/one_wire/one_wire_slave.c does the protocol). */

typedef void (*FuriHalIbuttonEdgeCallback)(void* context);

/**
 * Release the line and call `callback` from the GPIO interrupt on each
 * falling edge. The callback may poll the line for milliseconds (a whole
 * reader exchange); see docs/hardware/radio.md for the timing risk.
 */
void furi_hal_ibutton_slave_start(FuriHalIbuttonEdgeCallback callback, void* context);
void furi_hal_ibutton_slave_stop(void);
/** A free-running microsecond clock, usable in the callback. */
uint32_t furi_hal_ibutton_time_us(void);

#ifdef __cplusplus
}
#endif
