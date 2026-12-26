#pragma once

/* A level and how long it lasts, as Flipper's toolbox/level_duration.h
 * (the LEVEL_DURATION_BIG layout): what async Sub-GHz transmit callbacks and
 * protocol encoders yield. Besides a level, a value can mean "end of signal"
 * (reset) or "nothing yet, keep the line as it is for a guard time" (wait). */

#include <stdbool.h>
#include <stdint.h>

#define LEVEL_DURATION_BIG

#define LEVEL_DURATION_RESET 0U
#define LEVEL_DURATION_LEVEL_LOW 1U
#define LEVEL_DURATION_LEVEL_HIGH 2U
#define LEVEL_DURATION_WAIT 3U
#define LEVEL_DURATION_RESERVED 0x800000U

typedef struct {
    uint32_t duration : 30;
    uint8_t level : 2;
} LevelDuration;

static inline LevelDuration level_duration_make(bool level, uint32_t duration) {
    LevelDuration value;
    value.level = level ? LEVEL_DURATION_LEVEL_HIGH : LEVEL_DURATION_LEVEL_LOW;
    value.duration = duration;
    return value;
}

static inline LevelDuration level_duration_reset(void) {
    LevelDuration value;
    value.level = LEVEL_DURATION_RESET;
    value.duration = 0;
    return value;
}

static inline LevelDuration level_duration_wait(void) {
    LevelDuration value;
    value.level = LEVEL_DURATION_WAIT;
    value.duration = 0;
    return value;
}

static inline bool level_duration_is_reset(LevelDuration value) {
    return value.level == LEVEL_DURATION_RESET;
}

static inline bool level_duration_is_wait(LevelDuration value) {
    return value.level == LEVEL_DURATION_WAIT;
}

static inline bool level_duration_get_level(LevelDuration value) {
    return value.level == LEVEL_DURATION_LEVEL_HIGH;
}

static inline uint32_t level_duration_get_duration(LevelDuration value) {
    return value.duration;
}
