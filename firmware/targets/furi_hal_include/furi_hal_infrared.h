#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Infrared: a demodulating receiver and an LED the HAL keys with a carrier.
 * Timings are signed microseconds: positive = IR on (mark), negative = off. */

bool furi_hal_infrared_rx_start(void);
/**
 * Fetch captured timings, waiting up to timeout_ms for the first. A signal
 * ends with one negative timing of at least FURI_HAL_INFRARED_SILENCE_US.
 */
size_t furi_hal_infrared_rx_read(int32_t* timings, size_t max, uint32_t timeout_ms);
void furi_hal_infrared_rx_stop(void);

#define FURI_HAL_INFRARED_SILENCE_US 20000

/** Send one signal on a carrier. Blocks until done. Stops any capture. */
bool furi_hal_infrared_tx(const int32_t* timings, size_t count, uint32_t carrier_hz, uint8_t duty_percent);

#ifdef __cplusplus
}
#endif
