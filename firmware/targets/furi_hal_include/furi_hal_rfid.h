#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 * 125 kHz RFID through an EM4095 reader front end. The EM4095 makes the
 * field itself, at its antenna's resonance (125 kHz), and outputs the tag's
 * load modulation as a logic signal (DEMOD_OUT). Its MOD pin switches the
 * field off, which is how a T5577 is written. It cannot emulate a tag and
 * cannot sense another reader's field.
 *
 * The first part is Flipper's furi_hal_rfid API, mapped onto the EM4095:
 * "tim_read" (Flipper's carrier timer) is the field, pause/continue switch it
 * off and on, and capture reports DEMOD_OUT. See docs/hardware/radio.md.
 */

/** Field off, pins safe. */
void furi_hal_rfid_init(void);
/** Field off, front end powered down, capture stopped. */
void furi_hal_rfid_pins_reset(void);
/** Flipper grounds or releases its antenna; the EM4095 needs neither: no-op. */
void furi_hal_rfid_pin_pull_release(void);
void furi_hal_rfid_pin_pull_pulldown(void);

/**
 * Field on. `freq` and `duty_cycle` are ignored: the EM4095's carrier is its
 * antenna's resonance (125 kHz) with its own duty cycle, so other frequencies
 * (77.5 kHz DCF77 spoofing, 134.2 kHz FDX-B tuning) are not possible.
 * Blocks about 70 ms while the 5 V supply and the antenna settle.
 */
void furi_hal_rfid_tim_read_start(float freq, float duty_cycle);
/** Field off (MOD high on the chip), for a gap. */
void furi_hal_rfid_tim_read_pause(void);
/** Field back on. */
void furi_hal_rfid_tim_read_continue(void);
/** Field off and the front end powered down. */
void furi_hal_rfid_tim_read_stop(void);

/** Called with each level of DEMOD_OUT and how long it lasted, in microseconds, from a capture thread. */
typedef void (*FuriHalRfidReadCaptureCallback)(bool level, uint32_t duration, void* context);
void furi_hal_rfid_tim_read_capture_start(FuriHalRfidReadCaptureCallback callback, void* context);
void furi_hal_rfid_tim_read_capture_stop(void);

/** Flipper's carrier period and pulse: the EM4095 sets its own. Ignored. */
void furi_hal_rfid_set_read_period(uint32_t period);
void furi_hal_rfid_set_read_pulse(uint32_t pulse);

/** Sensing an external reader's field needs a pickup the EM4095 lacks: never present. */
void furi_hal_rfid_field_detect_start(void);
void furi_hal_rfid_field_detect_stop(void);
/** Always false; *frequency is set to 0. */
bool furi_hal_rfid_field_is_present(uint32_t* frequency);

/*
 * Fox One additions. Timings are signed microseconds: positive = high (or
 * field on), negative = low (or field off).
 */

/** Turn the field on and start capturing DEMOD_OUT. */
bool furi_hal_rfid_read_start(void);
size_t furi_hal_rfid_read(int32_t* timings, size_t max, uint32_t timeout_ms);
/** Stop capturing and turn the field off. */
void furi_hal_rfid_read_stop(void);

/**
 * Play a field sequence with the field already on (tim_read_start): positive
 * = field on, negative = field off. Hardware-timed (RMT on MOD), 1 us
 * resolution; returns when done, with the field on. This is how T5577 writes
 * go out (lib/lfrfid/tools/t5577.h builds the sequence).
 */
bool furi_hal_rfid_modulate(const int32_t* timings, size_t count);

#ifdef __cplusplus
}
#endif
