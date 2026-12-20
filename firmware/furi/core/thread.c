#include "thread.h"

#include <stdlib.h>
#include <string.h>

#include "check.h"
#include "kernel.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

#define FURI_THREAD_NAME_MAX 16

struct FuriThread {
    char name[FURI_THREAD_NAME_MAX];
    size_t stack_size;
    FuriThreadPriority priority;
    FuriThreadCallback callback;
    void* context;
    FuriThreadStateCallback state_callback;
    void* state_context;
    volatile FuriThreadState state;
    int32_t ret;
    TaskHandle_t task;
    SemaphoreHandle_t done;
};

static void furi_thread_set_state(FuriThread* thread, FuriThreadState state) {
    thread->state = state;
    if(thread->state_callback) {
        thread->state_callback(state, thread->state_context);
    }
}

static void furi_thread_body(void* arg) {
    FuriThread* thread = arg;
    furi_thread_set_state(thread, FuriThreadStateRunning);
    thread->ret = thread->callback(thread->context);
    furi_thread_set_state(thread, FuriThreadStateStopped);
    /* After this point the owner may free the thread, so it is not touched again. */
    SemaphoreHandle_t done = thread->done;
    xSemaphoreGive(done);
    vTaskDelete(NULL);
}

FuriThread* furi_thread_alloc(void) {
    FuriThread* thread = calloc(1, sizeof(FuriThread));
    furi_check(thread);
    thread->stack_size = 4096;
    thread->priority = FuriThreadPriorityNormal;
    thread->state = FuriThreadStateStopped;
    thread->done = xSemaphoreCreateBinary();
    furi_check(thread->done);
    strlcpy(thread->name, "furi", sizeof(thread->name));
    return thread;
}

FuriThread* furi_thread_alloc_ex(const char* name, uint32_t stack_size, FuriThreadCallback callback, void* context) {
    FuriThread* thread = furi_thread_alloc();
    furi_thread_set_name(thread, name);
    furi_thread_set_stack_size(thread, stack_size);
    furi_thread_set_callback(thread, callback);
    furi_thread_set_context(thread, context);
    return thread;
}

void furi_thread_free(FuriThread* thread) {
    furi_check(thread);
    furi_check(thread->state == FuriThreadStateStopped);
    vSemaphoreDelete(thread->done);
    free(thread);
}

void furi_thread_set_name(FuriThread* thread, const char* name) {
    furi_check(thread);
    strlcpy(thread->name, name ? name : "furi", sizeof(thread->name));
}

void furi_thread_set_stack_size(FuriThread* thread, size_t stack_size) {
    furi_check(thread && stack_size >= 2048);
    thread->stack_size = stack_size;
}

void furi_thread_set_callback(FuriThread* thread, FuriThreadCallback callback) {
    furi_check(thread);
    thread->callback = callback;
}

void furi_thread_set_context(FuriThread* thread, void* context) {
    furi_check(thread);
    thread->context = context;
}

void furi_thread_set_priority(FuriThread* thread, FuriThreadPriority priority) {
    furi_check(thread);
    thread->priority = priority;
}

void furi_thread_set_state_callback(FuriThread* thread, FuriThreadStateCallback callback) {
    furi_check(thread);
    thread->state_callback = callback;
}

void furi_thread_set_state_context(FuriThread* thread, void* context) {
    furi_check(thread);
    thread->state_context = context;
}

FuriThreadState furi_thread_get_state(FuriThread* thread) {
    furi_check(thread);
    return thread->state;
}

void furi_thread_start(FuriThread* thread) {
    furi_check(thread && thread->callback);
    furi_check(thread->state == FuriThreadStateStopped);
    xSemaphoreTake(thread->done, 0);
    furi_thread_set_state(thread, FuriThreadStateStarting);
    const BaseType_t created =
        xTaskCreate(furi_thread_body, thread->name, thread->stack_size, thread, (UBaseType_t)thread->priority, &thread->task);
    furi_check(created == pdPASS);
}

bool furi_thread_join(FuriThread* thread) {
    furi_check(thread);
    furi_check(xTaskGetCurrentTaskHandle() != thread->task);
    if(thread->state == FuriThreadStateStopped && thread->task == NULL) {
        return true; /* never started */
    }
    xSemaphoreTake(thread->done, portMAX_DELAY);
    /* Leave the semaphore signalled so a second join returns at once. */
    xSemaphoreGive(thread->done);
    return true;
}

int32_t furi_thread_get_return_code(FuriThread* thread) {
    furi_check(thread);
    furi_check(thread->state == FuriThreadStateStopped);
    return thread->ret;
}
