#pragma once

#include "base.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    FuriThreadStateStopped,
    FuriThreadStateStarting,
    FuriThreadStateRunning,
} FuriThreadState;

typedef enum {
    FuriThreadPriorityLow = 3,
    FuriThreadPriorityNormal = 5,
    FuriThreadPriorityHigh = 7,
} FuriThreadPriority;

typedef struct FuriThread FuriThread;

/** Thread body. The return value is kept and can be read after the thread stops. */
typedef int32_t (*FuriThreadCallback)(void* context);

/** Called on every state change, from the thread itself. */
typedef void (*FuriThreadStateCallback)(FuriThreadState state, void* context);

FuriThread* furi_thread_alloc(void);
FuriThread* furi_thread_alloc_ex(const char* name, uint32_t stack_size, FuriThreadCallback callback, void* context);

/** Free a thread. It must be stopped (join it first). */
void furi_thread_free(FuriThread* thread);

void furi_thread_set_name(FuriThread* thread, const char* name);
void furi_thread_set_stack_size(FuriThread* thread, size_t stack_size);
void furi_thread_set_callback(FuriThread* thread, FuriThreadCallback callback);
void furi_thread_set_context(FuriThread* thread, void* context);
void furi_thread_set_priority(FuriThread* thread, FuriThreadPriority priority);
void furi_thread_set_state_callback(FuriThread* thread, FuriThreadStateCallback callback);
void furi_thread_set_state_context(FuriThread* thread, void* context);

FuriThreadState furi_thread_get_state(FuriThread* thread);
void furi_thread_start(FuriThread* thread);

/** Wait for the thread to stop. */
bool furi_thread_join(FuriThread* thread);

int32_t furi_thread_get_return_code(FuriThread* thread);

#ifdef __cplusplus
}
#endif
