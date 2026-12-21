#include <furi.h>

#include <stdlib.h>

#include <ibutton/ibutton_worker.h>

#include "ibutton_protocols_i.h"

/* Flipper's iButton worker: a thread with one mode at a time, each mode a
 * start, a tick every IBUTTON_WORKER_TICK_MS and a stop. */

#define IBUTTON_WORKER_TICK_MS 100

typedef enum {
    iButtonWorkerModeIdle,
    iButtonWorkerModeRead,
    iButtonWorkerModeWriteId,
    iButtonWorkerModeWriteCopy,
    iButtonWorkerModeEmulate,
    iButtonWorkerModeExit,
} iButtonWorkerMode;

struct iButtonWorker {
    iButtonProtocols* protocols;
    iButtonKey* key;
    FuriThread* thread;
    FuriMessageQueue* modes;
    uint32_t emulated_seen;

    iButtonWorkerReadCallback read_cb;
    iButtonWorkerWriteCallback write_cb;
    iButtonWorkerEmulateCallback emulate_cb;
    void* cb_ctx;
};

static void mode_start(iButtonWorker* worker, iButtonWorkerMode mode) {
    if(mode == iButtonWorkerModeEmulate) {
        worker->emulated_seen = ibutton_protocols_get_emulated_count(worker->protocols);
        ibutton_protocols_emulate_start(worker->protocols, worker->key);
    }
}

static void mode_stop(iButtonWorker* worker, iButtonWorkerMode mode) {
    if(mode == iButtonWorkerModeEmulate) {
        ibutton_protocols_emulate_stop(worker->protocols, worker->key);
    }
}

/* Returns the mode to continue with. */
static iButtonWorkerMode mode_tick(iButtonWorker* worker, iButtonWorkerMode mode) {
    switch(mode) {
    case iButtonWorkerModeRead:
        if(ibutton_protocols_read(worker->protocols, worker->key)) {
            if(worker->read_cb) {
                worker->read_cb(worker->cb_ctx);
            }
            return iButtonWorkerModeIdle;
        }
        break;
    case iButtonWorkerModeWriteId: {
        const bool ok = ibutton_protocols_write_id(worker->protocols, worker->key);
        if(worker->write_cb) {
            worker->write_cb(worker->cb_ctx, ok ? iButtonWorkerWriteOK : iButtonWorkerWriteNoDetect);
        }
        break;
    }
    case iButtonWorkerModeWriteCopy:
        if(worker->write_cb) {
            worker->write_cb(worker->cb_ctx, iButtonWorkerWriteCannotWrite);
        }
        return iButtonWorkerModeIdle;
    case iButtonWorkerModeEmulate: {
        const uint32_t count = ibutton_protocols_get_emulated_count(worker->protocols);
        if(count != worker->emulated_seen) {
            worker->emulated_seen = count;
            if(worker->emulate_cb) {
                worker->emulate_cb(worker->cb_ctx, true);
            }
        }
        break;
    }
    default:
        break;
    }
    return mode;
}

static int32_t worker_thread(void* context) {
    iButtonWorker* worker = context;
    iButtonWorkerMode mode = iButtonWorkerModeIdle;
    while(mode != iButtonWorkerModeExit) {
        iButtonWorkerMode next;
        const uint32_t wait = mode == iButtonWorkerModeIdle ? FuriWaitForever : IBUTTON_WORKER_TICK_MS;
        if(furi_message_queue_get(worker->modes, &next, wait) == FuriStatusOk) {
            mode_stop(worker, mode);
            mode = next;
            mode_start(worker, mode);
            continue;
        }
        const iButtonWorkerMode after = mode_tick(worker, mode);
        if(after != mode) {
            mode_stop(worker, mode);
            mode = after;
            mode_start(worker, mode);
        }
    }
    return 0;
}

iButtonWorker* ibutton_worker_alloc(iButtonProtocols* protocols) {
    furi_check(protocols);
    iButtonWorker* worker = calloc(1, sizeof(iButtonWorker));
    furi_check(worker);
    worker->protocols = protocols;
    worker->modes = furi_message_queue_alloc(4, sizeof(iButtonWorkerMode));
    worker->thread = furi_thread_alloc_ex("iButtonWorker", 3 * 1024, worker_thread, worker);
    return worker;
}

void ibutton_worker_free(iButtonWorker* worker) {
    furi_check(worker);
    furi_thread_free(worker->thread);
    furi_message_queue_free(worker->modes);
    free(worker);
}

static void switch_mode(iButtonWorker* worker, iButtonWorkerMode mode) {
    furi_check(furi_message_queue_put(worker->modes, &mode, FuriWaitForever) == FuriStatusOk);
}

void ibutton_worker_start_thread(iButtonWorker* worker) {
    furi_check(worker);
    furi_thread_start(worker->thread);
}

void ibutton_worker_stop_thread(iButtonWorker* worker) {
    furi_check(worker);
    switch_mode(worker, iButtonWorkerModeExit);
    furi_thread_join(worker->thread);
}

void ibutton_worker_read_set_callback(iButtonWorker* worker, iButtonWorkerReadCallback callback, void* context) {
    furi_check(worker);
    worker->read_cb = callback;
    worker->cb_ctx = context;
}

void ibutton_worker_read_start(iButtonWorker* worker, iButtonKey* key) {
    furi_check(worker && key);
    worker->key = key;
    switch_mode(worker, iButtonWorkerModeRead);
}

void ibutton_worker_write_set_callback(iButtonWorker* worker, iButtonWorkerWriteCallback callback, void* context) {
    furi_check(worker);
    worker->write_cb = callback;
    worker->cb_ctx = context;
}

void ibutton_worker_write_id_start(iButtonWorker* worker, iButtonKey* key) {
    furi_check(worker && key);
    worker->key = key;
    switch_mode(worker, iButtonWorkerModeWriteId);
}

void ibutton_worker_write_copy_start(iButtonWorker* worker, iButtonKey* key) {
    furi_check(worker && key);
    worker->key = key;
    switch_mode(worker, iButtonWorkerModeWriteCopy);
}

void ibutton_worker_emulate_set_callback(iButtonWorker* worker, iButtonWorkerEmulateCallback callback, void* context) {
    furi_check(worker);
    worker->emulate_cb = callback;
    worker->cb_ctx = context;
}

void ibutton_worker_emulate_start(iButtonWorker* worker, iButtonKey* key) {
    furi_check(worker && key);
    worker->key = key;
    switch_mode(worker, iButtonWorkerModeEmulate);
}

void ibutton_worker_stop(iButtonWorker* worker) {
    furi_check(worker);
    switch_mode(worker, iButtonWorkerModeIdle);
}
