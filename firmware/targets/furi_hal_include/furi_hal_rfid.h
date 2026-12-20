#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* 125 kHz RFID reader. The front end powers a tag with its field and outputs
 * the tag's load modulation as a logic signal; decoding is the caller's.
 * Timings are signed microseconds: positive = high, negative = low. */

/** Turn the field on and start capturing. */
bool furi_hal_rfid_read_start(void);
size_t furi_hal_rfid_read(int32_t* timings, size_t max, uint32_t timeout_ms);
/** Stop capturing and turn the field off. */
void furi_hal_rfid_read_stop(void);

#ifdef __cplusplus
}
#endif
