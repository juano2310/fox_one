#include "subghz_tx_shaper.h"

#include <stddef.h>

enum {
    ShaperIdle, /* waiting for the first high */
    ShaperRun,
    ShaperEnding, /* reset seen, the high in progress still to go out */
    ShaperDone,
};

void subghz_tx_shaper_init(SubGhzTxShaper* shaper, SubGhzTxShaperYield yield, void* context) {
    shaper->yield = yield;
    shaper->context = context;
    shaper->state = ShaperIdle;
    shaper->level = false;
    shaper->pending = 0;
    shaper->high_us = 0;
    shaper->low_us = 0;
}

static bool emit(SubGhzTxShaper* shaper, bool level, uint32_t duration, bool* out_level, uint32_t* out_duration) {
    *out_level = level;
    *out_duration = duration;
    if(level) {
        shaper->high_us += duration;
    } else {
        shaper->low_us += duration;
    }
    return true;
}

bool subghz_tx_shaper_next(SubGhzTxShaper* shaper, bool* level, uint32_t* duration) {
    if(shaper->state == ShaperDone || shaper->yield == NULL) {
        return false;
    }
    if(shaper->state == ShaperEnding) {
        shaper->state = ShaperDone;
        return shaper->pending > 0 && emit(shaper, true, shaper->pending, level, duration);
    }
    /* A callback that never ends a run would spin here forever; so would Flipper's. */
    while(true) {
        const LevelDuration value = shaper->yield(shaper->context);
        if(level_duration_is_reset(value)) {
            shaper->state = shaper->level ? ShaperEnding : ShaperDone;
            return subghz_tx_shaper_next(shaper, level, duration);
        }
        if(level_duration_is_wait(value)) {
            const bool held = shaper->level;
            const uint32_t total = shaper->pending + SUBGHZ_TX_SHAPER_GUARD_US;
            shaper->level = !shaper->level;
            shaper->pending = 0;
            return emit(shaper, held, total, level, duration);
        }
        const bool value_level = level_duration_get_level(value);
        const uint32_t value_duration = level_duration_get_duration(value);
        if(shaper->state == ShaperIdle) {
            if(value_level == shaper->level) {
                continue; /* the line is already there */
            }
            shaper->state = ShaperRun;
            shaper->level = value_level;
            shaper->pending = 0;
        }
        if(value_level == shaper->level) {
            shaper->pending += value_duration;
            continue;
        }
        const bool held = shaper->level;
        const uint32_t total = shaper->pending;
        shaper->level = value_level;
        shaper->pending = value_duration;
        if(total > 0) {
            return emit(shaper, held, total, level, duration);
        }
        /* Nothing was held (a flip right after a wait): no edge to make. */
    }
}
