#include "flipper.h"

#define TAG "Flipper"

void flipper_init(void) {
    FURI_LOG_I(TAG, "Starting %u services", (unsigned)FLIPPER_SERVICES_COUNT);
    for(size_t i = 0; i < FLIPPER_SERVICES_COUNT; i++) {
        const FlipperInternalApplication* service = &FLIPPER_SERVICES[i];
        FURI_LOG_I(TAG, "Starting service %s", service->name);
        FuriThread* thread = furi_thread_alloc_ex(service->name, service->stack_size, service->app, NULL);
        /* Service threads live for as long as the device is on, so the handle is not kept. */
        furi_thread_start(thread);
    }
    FURI_LOG_I(TAG, "Startup complete");
}
