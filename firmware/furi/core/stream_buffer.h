#pragma once

#include "base.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct FuriStreamBuffer FuriStreamBuffer;

/** A byte pipe from one writer to one reader. */
FuriStreamBuffer* furi_stream_buffer_alloc(size_t size, size_t trigger_level);
void furi_stream_buffer_free(FuriStreamBuffer* instance);

/** Returns the number of bytes actually written (less than `length` if the buffer filled up). */
size_t furi_stream_buffer_send(FuriStreamBuffer* instance, const void* data, size_t length, uint32_t timeout);

/** Returns the number of bytes read; 0 on timeout. */
size_t furi_stream_buffer_receive(FuriStreamBuffer* instance, void* data, size_t length, uint32_t timeout);

bool furi_stream_buffer_reset(FuriStreamBuffer* instance);

#ifdef __cplusplus
}
#endif
