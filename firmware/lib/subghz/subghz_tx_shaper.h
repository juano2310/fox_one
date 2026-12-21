#pragma once

#include <stdbool.h>
#include <stdint.h>

#include <toolbox/level_duration.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Turns the LevelDuration stream of a Flipper async transmit callback into
 * the levels the data pin holds, with the same rules as Flipper's
 * furi_hal_subghz async TX:
 *
 * - the pin starts low; values before the first high are dropped;
 * - runs of the same level are merged;
 * - a "wait" holds the current level for a further guard time (999 us) and
 *   then flips it;
 * - a "reset" ends the signal (after the high in progress, if any).
 *
 * Each call to subghz_tx_shaper_next() consumes as many callback values as it
 * needs and returns the next level to hold and for how long. It runs in the
 * transmitter's refill interrupt on the board, so it does nothing but arithmetic.
 */
#define SUBGHZ_TX_SHAPER_GUARD_US 999u

typedef LevelDuration (*SubGhzTxShaperYield)(void* context);

typedef struct {
    SubGhzTxShaperYield yield;
    void* context;
    uint8_t state;
    bool level;
    uint32_t pending;
    uint64_t high_us; /* totals, for the duty cycle */
    uint64_t low_us;
} SubGhzTxShaper;

void subghz_tx_shaper_init(SubGhzTxShaper* shaper, SubGhzTxShaperYield yield, void* context);
/** The next level and its duration (microseconds, > 0). False once the signal has ended. */
bool subghz_tx_shaper_next(SubGhzTxShaper* shaper, bool* level, uint32_t* duration);

#ifdef __cplusplus
}
#endif
