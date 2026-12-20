#pragma once

#include "base.h"

#ifdef __cplusplus
extern "C" {
#endif

/** True when called from an interrupt handler. */
bool furi_kernel_is_irq(void);

/** Milliseconds since boot. */
uint32_t furi_get_tick(void);

/** Convert milliseconds to RTOS ticks, rounding up. FuriWaitForever maps to "no timeout". */
uint32_t furi_ms_to_ticks(uint32_t milliseconds);

void furi_delay_ms(uint32_t milliseconds);

/** Busy-wait. For bit-banged protocols only. */
void furi_delay_us(uint32_t microseconds);

#ifdef __cplusplus
}
#endif
