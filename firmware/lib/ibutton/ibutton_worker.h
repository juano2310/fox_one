#pragma once

#include "ibutton_protocols.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Flipper's iButton worker (lib/ibutton/ibutton_worker.h): a thread that
 * reads, writes or emulates while the app runs its UI. Compiled with the
 * applications (applications/drivers/ibutton/ibutton_worker.c). */

typedef enum {
    iButtonWorkerWriteOK,
    iButtonWorkerWriteSameKey,
    iButtonWorkerWriteNoDetect,
    iButtonWorkerWriteCannotWrite,
} iButtonWorkerWriteResult;

typedef void (*iButtonWorkerReadCallback)(void* context);
typedef void (*iButtonWorkerWriteCallback)(void* context, iButtonWorkerWriteResult result);
typedef void (*iButtonWorkerEmulateCallback)(void* context, bool emulated);

typedef struct iButtonWorker iButtonWorker;

iButtonWorker* ibutton_worker_alloc(iButtonProtocols* protocols);
void ibutton_worker_free(iButtonWorker* worker);
void ibutton_worker_start_thread(iButtonWorker* worker);
void ibutton_worker_stop_thread(iButtonWorker* worker);

void ibutton_worker_read_set_callback(iButtonWorker* worker, iButtonWorkerReadCallback callback, void* context);
/** Poll for a key; once read into `key`, callback, and back to idle. */
void ibutton_worker_read_start(iButtonWorker* worker, iButtonKey* key);

void ibutton_worker_write_set_callback(iButtonWorker* worker, iButtonWorkerWriteCallback callback, void* context);
/** Keep trying to write the key's ID to a blank, calling back after each try, until stopped. */
void ibutton_worker_write_id_start(iButtonWorker* worker, iButtonKey* key);
/** Not supported on Fox One: calls back iButtonWorkerWriteCannotWrite. */
void ibutton_worker_write_copy_start(iButtonWorker* worker, iButtonKey* key);

void ibutton_worker_emulate_set_callback(iButtonWorker* worker, iButtonWorkerEmulateCallback callback, void* context);
/** Answer readers as `key` until stopped; callback (true) after each exchange. */
void ibutton_worker_emulate_start(iButtonWorker* worker, iButtonKey* key);

/** Back to idle. */
void ibutton_worker_stop(iButtonWorker* worker);

#ifdef __cplusplus
}
#endif
