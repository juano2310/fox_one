#include "timer.h"

#include <stdlib.h>

#include "check.h"
#include "kernel.h"
#include "freertos/FreeRTOS.h"
#include "freertos/timers.h"

struct FuriTimer {
    TimerHandle_t handle;
    FuriTimerCallback callback;
    void* context;
};

static void furi_timer_trampoline(TimerHandle_t handle) {
    FuriTimer* instance = pvTimerGetTimerID(handle);
    instance->callback(instance->context);
}

FuriTimer* furi_timer_alloc(FuriTimerCallback callback, FuriTimerType type, void* context) {
    furi_check(callback);
    FuriTimer* instance = malloc(sizeof(FuriTimer));
    furi_check(instance);
    instance->callback = callback;
    instance->context = context;
    instance->handle =
        xTimerCreate("furi", 1, type == FuriTimerTypePeriodic ? pdTRUE : pdFALSE, instance, furi_timer_trampoline);
    furi_check(instance->handle);
    return instance;
}

void furi_timer_free(FuriTimer* instance) {
    furi_check(instance);
    furi_check(xTimerDelete(instance->handle, portMAX_DELAY) == pdPASS);
    /* The delete is carried out by the timer task; give it time before the memory goes. */
    furi_delay_ms(20);
    free(instance);
}

FuriStatus furi_timer_start(FuriTimer* instance, uint32_t milliseconds) {
    furi_check(instance && milliseconds > 0);
    const BaseType_t ok = xTimerChangePeriod(instance->handle, furi_ms_to_ticks(milliseconds), portMAX_DELAY);
    return ok == pdPASS ? FuriStatusOk : FuriStatusError;
}

FuriStatus furi_timer_stop(FuriTimer* instance) {
    furi_check(instance);
    const BaseType_t ok = xTimerStop(instance->handle, portMAX_DELAY);
    return ok == pdPASS ? FuriStatusOk : FuriStatusError;
}
