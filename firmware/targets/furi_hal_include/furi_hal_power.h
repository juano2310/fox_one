#pragma once

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    bool gauge_present; /* false when the fuel gauge does not answer */
    uint8_t percent;
    uint16_t millivolts;
    bool charging;
} FuriHalPowerInfo;

/** Read the battery state from the fuel gauge. */
bool furi_hal_power_get_info(FuriHalPowerInfo* info);

#ifdef __cplusplus
}
#endif
