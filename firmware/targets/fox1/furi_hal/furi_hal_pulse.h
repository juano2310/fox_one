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

#ifdef __cplusplus
}
#endif
