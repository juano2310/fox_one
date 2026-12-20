#pragma once

#include <furi.h>
#include <furi_hal_power.h>

#ifdef __cplusplus
extern "C" {
#endif

/** The power service: watches the battery and tells the phone when it changes. */
#define RECORD_POWER "power"

typedef struct Power Power;
typedef FuriHalPowerInfo PowerInfo;

/** The most recent battery reading. */
void power_get_info(Power* power, PowerInfo* info);

#ifdef __cplusplus
}
#endif
