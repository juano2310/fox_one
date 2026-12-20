#include "mutex.h"

#include <stdlib.h>

#include "check.h"
#include "kernel.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

struct FuriMutex {
    SemaphoreHandle_t handle;
    FuriMutexType type;
};

FuriMutex* furi_mutex_alloc(FuriMutexType type) {
    FuriMutex* instance = malloc(sizeof(FuriMutex));
    furi_check(instance);
    instance->type = type;
    instance->handle = (type == FuriMutexTypeRecursive) ? xSemaphoreCreateRecursiveMutex() :
                                                          xSemaphoreCreateMutex();
    furi_check(instance->handle);
    return instance;
}

void furi_mutex_free(FuriMutex* instance) {
    furi_check(instance);
    vSemaphoreDelete(instance->handle);
    free(instance);
}

FuriStatus furi_mutex_acquire(FuriMutex* instance, uint32_t timeout) {
    furi_check(instance);
    const TickType_t ticks = furi_ms_to_ticks(timeout);
    const BaseType_t taken = (instance->type == FuriMutexTypeRecursive) ?
                                 xSemaphoreTakeRecursive(instance->handle, ticks) :
                                 xSemaphoreTake(instance->handle, ticks);
    return taken == pdTRUE ? FuriStatusOk : FuriStatusErrorTimeout;
}

FuriStatus furi_mutex_release(FuriMutex* instance) {
    furi_check(instance);
    const BaseType_t given = (instance->type == FuriMutexTypeRecursive) ?
                                 xSemaphoreGiveRecursive(instance->handle) :
                                 xSemaphoreGive(instance->handle);
    return given == pdTRUE ? FuriStatusOk : FuriStatusErrorResource;
}
