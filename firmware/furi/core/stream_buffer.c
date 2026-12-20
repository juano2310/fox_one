#include "stream_buffer.h"

#include "check.h"
#include "kernel.h"
#include "freertos/FreeRTOS.h"
#include "freertos/stream_buffer.h"

FuriStreamBuffer* furi_stream_buffer_alloc(size_t size, size_t trigger_level) {
    StreamBufferHandle_t handle = xStreamBufferCreate(size, trigger_level);
    furi_check(handle);
    return (FuriStreamBuffer*)handle;
}

void furi_stream_buffer_free(FuriStreamBuffer* instance) {
    furi_check(instance);
    vStreamBufferDelete((StreamBufferHandle_t)instance);
}

size_t furi_stream_buffer_send(FuriStreamBuffer* instance, const void* data, size_t length, uint32_t timeout) {
    furi_check(instance);
    return xStreamBufferSend((StreamBufferHandle_t)instance, data, length, furi_ms_to_ticks(timeout));
}

size_t furi_stream_buffer_receive(FuriStreamBuffer* instance, void* data, size_t length, uint32_t timeout) {
    furi_check(instance);
    return xStreamBufferReceive((StreamBufferHandle_t)instance, data, length, furi_ms_to_ticks(timeout));
}

bool furi_stream_buffer_reset(FuriStreamBuffer* instance) {
    furi_check(instance);
    return xStreamBufferReset((StreamBufferHandle_t)instance) == pdPASS;
}
