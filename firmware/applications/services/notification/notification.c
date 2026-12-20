#include "notification.h"

#include <furi_hal.h>
#include <rpc/rpc.h>

#define TAG "NotificationSrv"

const NotificationSequence sequence_success = {.name = "success", .blinks = 1, .blink_ms = 200};
const NotificationSequence sequence_error = {.name = "error", .blinks = 3, .blink_ms = 80};
const NotificationSequence sequence_single_vibro = {.name = "single", .blinks = 1, .blink_ms = 40};

struct NotificationApp {
    FuriMessageQueue* queue;
};

void notification_message(NotificationApp* app, const NotificationSequence* sequence) {
    furi_check(app && sequence);
    if(furi_message_queue_put(app->queue, &sequence, 0) != FuriStatusOk) {
        FURI_LOG_W(TAG, "Queue full, notification dropped");
    }
}

int32_t notification_srv(void* p) {
    UNUSED(p);
    NotificationApp* app = calloc(1, sizeof(NotificationApp));
    furi_check(app);
    app->queue = furi_message_queue_alloc(8, sizeof(const NotificationSequence*));
    furi_record_create(RECORD_NOTIFICATION, app);
    Rpc* rpc = furi_record_open(RECORD_RPC);
    FURI_LOG_I(TAG, "Started");

    for(;;) {
        const NotificationSequence* sequence = NULL;
        if(furi_message_queue_get(app->queue, &sequence, FuriWaitForever) != FuriStatusOk || !sequence) {
            continue;
        }
        if(rpc_is_connected(rpc)) {
            JsonWriter* json = rpc_event_begin(rpc, "notify");
            json_kv_string(json, "seq", sequence->name);
            rpc_event_end(rpc);
        }
        for(uint8_t i = 0; i < sequence->blinks; i++) {
            furi_hal_light_set(true);
            furi_delay_ms(sequence->blink_ms);
            furi_hal_light_set(false);
            furi_delay_ms(sequence->blink_ms);
        }
    }
    return 0;
}
