#include "loader.h"

#include <string.h>

#include <bt/bt.h>
#include <flipper.h>
#include <gui/gui.h>
#include <rpc/rpc.h>

#define TAG "LoaderSrv"

/* An application left running with no phone linked is closed after this
 * long: nobody can see it, and its radio drains the battery. Long enough to
 * walk out of range and back, or to restart the phone app. */
#ifndef LOADER_UNLINKED_EXIT_MS
#define LOADER_UNLINKED_EXIT_MS (5 * 60 * 1000)
#endif
#define LOADER_POLL_MS 1000

typedef enum {
    LoaderMessageAppClosed,
} LoaderMessage;

struct Loader {
    FuriMutex* mutex;
    FuriMessageQueue* queue;
    Gui* gui;
    Rpc* rpc;
    Bt* bt;
    FuriThread* app_thread;
    const FlipperInternalApplication* app;

    /* Loader thread only. */
    bool unlinked; /* an application runs and no phone is linked */
    uint32_t unlinked_since;
    bool unlinked_exit_sent;
};

static const FlipperInternalApplication* loader_find_in(const FlipperInternalApplication* apps, size_t count, const char* appid) {
    for(size_t i = 0; i < count; i++) {
        if(strcmp(apps[i].appid, appid) == 0) {
            return &apps[i];
        }
    }
    return NULL;
}

static const FlipperInternalApplication* loader_find(const char* appid) {
    const FlipperInternalApplication* app = loader_find_in(FLIPPER_APPS, FLIPPER_APPS_COUNT, appid);
    if(!app) {
        app = loader_find_in(FLIPPER_SETTINGS_APPS, FLIPPER_SETTINGS_APPS_COUNT, appid);
    }
    if(!app) {
        app = loader_find_in(FLIPPER_DEBUG_APPS, FLIPPER_DEBUG_APPS_COUNT, appid);
    }
    return app;
}

static void loader_send_state(Loader* loader, const char* appid, bool running) {
    if(!rpc_is_connected(loader->rpc)) {
        return;
    }
    JsonWriter* json = rpc_event_begin(loader->rpc, "app.state");
    json_kv_string(json, "app", appid);
    json_kv_bool(json, "running", running);
    rpc_event_end(loader->rpc);
}

/* Runs in the application's thread as it starts and as it ends. */
static void loader_thread_state_callback(FuriThreadState state, void* context) {
    Loader* loader = context;
    if(state == FuriThreadStateStopped) {
        const LoaderMessage message = LoaderMessageAppClosed;
        furi_message_queue_put(loader->queue, &message, FuriWaitForever);
    }
}

LoaderStatus loader_start(Loader* loader, const char* appid, const char* args) {
    furi_check(loader && appid);
    LoaderStatus status = LoaderStatusOk;
    furi_mutex_acquire(loader->mutex, FuriWaitForever);
    const FlipperInternalApplication* app = loader_find(appid);
    if(loader->app_thread) {
        status = LoaderStatusErrorAppStarted;
    } else if(!app) {
        status = LoaderStatusErrorUnknownApp;
    } else {
        FURI_LOG_I(TAG, "Starting %s", app->name);
        loader->app = app;
        gui_set_app_id(loader->gui, app->appid);
        loader->app_thread = furi_thread_alloc_ex(app->name, app->stack_size, app->app, (void*)args);
        furi_thread_set_state_callback(loader->app_thread, loader_thread_state_callback);
        furi_thread_set_state_context(loader->app_thread, loader);
        furi_thread_start(loader->app_thread);
    }
    furi_mutex_release(loader->mutex);
    if(status == LoaderStatusOk) {
        bt_set_fast_link(loader->bt, true);
    }
    return status;
}

bool loader_is_locked(Loader* loader) {
    furi_check(loader);
    furi_mutex_acquire(loader->mutex, FuriWaitForever);
    const bool locked = loader->app_thread != NULL;
    furi_mutex_release(loader->mutex);
    return locked;
}

bool loader_signal_exit(Loader* loader) {
    furi_check(loader);
    if(!loader_is_locked(loader)) {
        return false;
    }
    return gui_request_stop(loader->gui);
}

/* ---- rpc ---- */

static void loader_write_apps(JsonWriter* json, const FlipperInternalApplication* apps, size_t count, const char* category) {
    for(size_t i = 0; i < count; i++) {
        json_object_begin(json);
        json_kv_string(json, "id", apps[i].appid);
        json_kv_string(json, "name", apps[i].name);
        json_kv_string(json, "cat", category);
        json_kv_string(json, "icon", apps[i].icon);
        json_kv_int(json, "order", apps[i].order);
        json_object_end(json);
    }
}

static void loader_rpc_list(Rpc* rpc, const RpcRequest* request, void* context) {
    UNUSED(context);
    JsonWriter* json = rpc_response_begin(rpc, request);
    json_key(json, "apps");
    json_array_begin(json);
    loader_write_apps(json, FLIPPER_APPS, FLIPPER_APPS_COUNT, "main");
    loader_write_apps(json, FLIPPER_SETTINGS_APPS, FLIPPER_SETTINGS_APPS_COUNT, "settings");
    loader_write_apps(json, FLIPPER_DEBUG_APPS, FLIPPER_DEBUG_APPS_COUNT, "debug");
    json_array_end(json);
    rpc_response_end(rpc);
}

static void loader_rpc_start(Rpc* rpc, const RpcRequest* request, void* context) {
    Loader* loader = context;
    const char* appid = json_get_string(request->args, "app", "");
    switch(loader_start(loader, appid, NULL)) {
    case LoaderStatusOk:
        rpc_send_ok(rpc, request);
        loader_send_state(loader, appid, true);
        break;
    case LoaderStatusErrorAppStarted:
        rpc_send_error(rpc, request, "busy");
        break;
    default:
        rpc_send_error(rpc, request, "unknown app");
        break;
    }
}

static void loader_rpc_exit(Rpc* rpc, const RpcRequest* request, void* context) {
    Loader* loader = context;
    /* Not an error when nothing runs: the phone only wants the app gone. */
    loader_signal_exit(loader);
    rpc_send_ok(rpc, request);
}

/* Runs every LOADER_POLL_MS in the loader thread. */
static void loader_check_unlinked(Loader* loader) {
    if(rpc_is_connected(loader->rpc) || !loader_is_locked(loader)) {
        loader->unlinked = false;
        return;
    }
    const uint32_t now = furi_get_tick();
    if(!loader->unlinked) {
        loader->unlinked = true;
        loader->unlinked_since = now;
        loader->unlinked_exit_sent = false;
    } else if(!loader->unlinked_exit_sent && now - loader->unlinked_since >= LOADER_UNLINKED_EXIT_MS) {
        loader->unlinked_exit_sent = true;
        FURI_LOG_I(TAG, "No phone for %lu s: closing %s", (unsigned long)(LOADER_UNLINKED_EXIT_MS / 1000), loader->app->name);
        loader_signal_exit(loader);
    }
}

int32_t loader_srv(void* p) {
    UNUSED(p);
    Loader* loader = calloc(1, sizeof(Loader));
    furi_check(loader);
    loader->mutex = furi_mutex_alloc(FuriMutexTypeNormal);
    loader->queue = furi_message_queue_alloc(4, sizeof(LoaderMessage));
    loader->gui = furi_record_open(RECORD_GUI);
    loader->rpc = furi_record_open(RECORD_RPC);
    loader->bt = furi_record_open(RECORD_BT);
    rpc_add_handler(loader->rpc, "app.list", loader_rpc_list, loader);
    rpc_add_handler(loader->rpc, "app.start", loader_rpc_start, loader);
    rpc_add_handler(loader->rpc, "app.exit", loader_rpc_exit, loader);
    furi_record_create(RECORD_LOADER, loader);
    FURI_LOG_I(
        TAG,
        "Started, %u applications",
        (unsigned)(FLIPPER_APPS_COUNT + FLIPPER_SETTINGS_APPS_COUNT + FLIPPER_DEBUG_APPS_COUNT));

    for(;;) {
        LoaderMessage message;
        if(furi_message_queue_get(loader->queue, &message, LOADER_POLL_MS) != FuriStatusOk) {
            loader_check_unlinked(loader);
            continue;
        }
        /* The application's entry point has returned: collect its thread. */
        furi_mutex_acquire(loader->mutex, FuriWaitForever);
        FuriThread* thread = loader->app_thread;
        const FlipperInternalApplication* app = loader->app;
        furi_mutex_release(loader->mutex);
        if(!thread) {
            continue;
        }
        furi_thread_join(thread);
        FURI_LOG_I(TAG, "%s closed, code %ld", app->name, (long)furi_thread_get_return_code(thread));
        furi_thread_free(thread);

        furi_mutex_acquire(loader->mutex, FuriWaitForever);
        loader->app_thread = NULL;
        loader->app = NULL;
        gui_set_app_id(loader->gui, "");
        furi_mutex_release(loader->mutex);
        bt_set_fast_link(loader->bt, false);
        bt_app_closed(loader->bt);
        loader_send_state(loader, app->appid, false);
    }
    return 0;
}
