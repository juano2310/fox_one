#pragma once

#include "base.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    FuriTimerTypeOnce,
    FuriTimerTypePeriodic,
} FuriTimerType;

typedef struct FuriTimer FuriTimer;

/** Runs in the RTOS timer task: keep it short and never block. */
typedef void (*FuriTimerCallback)(void* context);

FuriTimer* furi_timer_alloc(FuriTimerCallback callback, FuriTimerType type, void* context);
void furi_timer_free(FuriTimer* instance);

/** Start or restart the timer with a period in milliseconds. */
FuriStatus furi_timer_start(FuriTimer* instance, uint32_t milliseconds);
FuriStatus furi_timer_stop(FuriTimer* instance);

#ifdef __cplusplus
}
#endif
