#include "message_queue.h"

#include "check.h"
#include "kernel.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"

/* A FuriMessageQueue is a FreeRTOS queue handle; the struct is never defined. */

FuriMessageQueue* furi_message_queue_alloc(uint32_t msg_count, uint32_t msg_size) {
    QueueHandle_t handle = xQueueCreate(msg_count, msg_size);
    furi_check(handle);
    return (FuriMessageQueue*)handle;
}

void furi_message_queue_free(FuriMessageQueue* instance) {
    furi_check(instance);
    vQueueDelete((QueueHandle_t)instance);
}

FuriStatus furi_message_queue_put(FuriMessageQueue* instance, const void* msg, uint32_t timeout) {
    furi_check(instance && msg);
    furi_check(!furi_kernel_is_irq());
    const BaseType_t sent = xQueueSend((QueueHandle_t)instance, msg, furi_ms_to_ticks(timeout));
    return sent == pdTRUE ? FuriStatusOk : FuriStatusErrorTimeout;
}

FuriStatus furi_message_queue_get(FuriMessageQueue* instance, void* msg, uint32_t timeout) {
    furi_check(instance && msg);
    const BaseType_t got = xQueueReceive((QueueHandle_t)instance, msg, furi_ms_to_ticks(timeout));
    return got == pdTRUE ? FuriStatusOk : FuriStatusErrorTimeout;
}

uint32_t furi_message_queue_get_count(FuriMessageQueue* instance) {
    furi_check(instance);
    return (uint32_t)uxQueueMessagesWaiting((QueueHandle_t)instance);
}
