#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Private to this target: pulse capture and playback on the RMT peripheral.
 * The Sub-GHz, infrared and RFID HALs are thin layers over it.
 * Timings are signed microseconds: positive = active, negative = idle. */

typedef struct FuriHalPulseRx FuriHalPulseRx;

/**
 * Start capturing a pin. `invert` makes a low pin the active (positive) level.
 * A level that lasts longer than idle_us (at most 32000) ends a burst; it is
 * reported as one negative timing of idle_us. NULL if no channel is free.
 */
FuriHalPulseRx* furi_hal_pulse_rx_start(int gpio, bool invert, uint32_t idle_us);
size_t furi_hal_pulse_rx_read(FuriHalPulseRx* rx, int32_t* timings, size_t max, uint32_t timeout_ms);
void furi_hal_pulse_rx_stop(FuriHalPulseRx* rx);

/**
 * Play timings on a pin, `repeat` times, and wait until done. carrier_hz 0
 * drives plain levels; otherwise active periods are chopped at that frequency.
 * The pin is left low.
 */
bool furi_hal_pulse_tx(int gpio, const int32_t* timings, size_t count, uint32_t repeat, uint32_t carrier_hz, uint8_t duty_percent);

/**
 * Play timings once on a pin that idles high: positive = high, negative =
 * low. The RMT output is inverted, so the pin stays high from the moment the
 * channel takes it until the first low, and it is left high.
 */
bool furi_hal_pulse_tx_idle_high(int gpio, const int32_t* timings, size_t count);

/**
 * Streamed playback, for signals produced while they are sent. `yield` gives
 * the next level and how long to hold it (microseconds, any length), or
 * false at the end. It is called from rmt_transmit() first, then from the
 * RMT interrupt each time 48 symbols have gone out: it must be quick and must
 * not block. If it is late the output glitches (the RMT holds 96 symbols and
 * nothing more). The pin starts and ends low.
 */
typedef bool (*FuriHalPulseTxYield)(void* context, bool* level, uint32_t* duration);
typedef struct FuriHalPulseTxStream FuriHalPulseTxStream;
FuriHalPulseTxStream* furi_hal_pulse_tx_stream_start(int gpio, FuriHalPulseTxYield yield, void* context);
/** True once yield has ended the signal and the last level has gone out. */
bool furi_hal_pulse_tx_stream_is_done(const FuriHalPulseTxStream* stream);
/** Stop (mid-signal if need be), free, and leave the pin low. */
void furi_hal_pulse_tx_stream_stop(FuriHalPulseTxStream* stream);

#ifdef __cplusplus
}
#endif
