#include "gui.h"

#include <string.h>

#include <rpc/rpc.h>

#define TAG "GuiSrv"
#define GUI_APP_ID_MAX 32

struct Gui {
    FuriMutex* mutex;
    Rpc* rpc;
    GuiRemoteTarget target;
    bool attached;
    bool stop_pending; /* a stop was asked for before the application attached */
    char app_id[GUI_APP_ID_MAX];
};

void gui_attach(Gui* gui, const GuiRemoteTarget* target) {
    furi_check(gui && target && target->post_event && target->request_update && target->request_stop);
    furi_mutex_acquire(gui->mutex, FuriWaitForever);
    furi_check(!gui->attached); /* one foreground application at a time */
    gui->target = *target;
    gui->attached = true;
    if(gui->stop_pending) {
        /* The phone asked to close the application while it was still starting. */
        gui->stop_pending = false;
        gui->target.request_stop(gui->target.context);
    }
    furi_mutex_release(gui->mutex);
}

void gui_detach(Gui* gui, void* context) {
    furi_check(gui);
    furi_mutex_acquire(gui->mutex, FuriWaitForever);
    const bool was_attached = gui->attached && gui->target.context == context;
    if(was_attached) {
        gui->attached = false;
    }
    furi_mutex_release(gui->mutex);
    if(was_attached) {
        gui_send_view(gui, 0, NULL, NULL);
    }
}

void gui_send_view(Gui* gui, uint32_t vid, GuiSerializeCallback serialize, void* context) {
    furi_check(gui);
    if(!rpc_is_connected(gui->rpc)) {
        return; /* nobody is looking; the phone asks again with gui.sync when it links */
    }
    JsonWriter* json = rpc_event_begin(gui->rpc, "gui.view");
    json_kv_string(json, "app", gui->app_id);
    json_kv_int(json, "vid", (int32_t)vid);
    json_key(json, "view");
    if(serialize) {
        serialize(json, context);
    } else {
        json_null(json);
    }
    rpc_event_end(gui->rpc);
}

void gui_set_app_id(Gui* gui, const char* appid) {
    furi_check(gui);
    furi_mutex_acquire(gui->mutex, FuriWaitForever);
    strlcpy(gui->app_id, appid ? appid : "", sizeof(gui->app_id));
    gui->stop_pending = false; /* a request for the previous application does not carry over */
    furi_mutex_release(gui->mutex);
}

bool gui_request_stop(Gui* gui) {
    furi_check(gui);
    furi_mutex_acquire(gui->mutex, FuriWaitForever);
    const bool attached = gui->attached;
    if(attached) {
        gui->target.request_stop(gui->target.context);
    } else {
        gui->stop_pending = true; /* delivered by gui_attach() */
    }
    furi_mutex_release(gui->mutex);
    return attached;
}

/* gui.event: {"vid": n, "t": "select" | "back" | "ok" | "button" | "text" | "change", ...} */
static void gui_rpc_event(Rpc* rpc, const RpcRequest* request, void* context) {
    Gui* gui = context;
    GuiRemoteEvent event = {0};
    int32_t vid = 0;
    const char* type = json_get_string(request->args, "t", NULL);
    if(!type || !json_get_int(request->args, "vid", &vid)) {
        rpc_send_error(rpc, request, "bad event");
        return;
    }
    event.vid = (uint32_t)vid;
    json_get_int(request->args, "i", &event.index);
    json_get_int(request->args, "c", &event.choice);

    if(strcmp(type, "select") == 0) {
        event.type = GuiRemoteEventSelect;
    } else if(strcmp(type, "back") == 0) {
        event.type = GuiRemoteEventBack;
    } else if(strcmp(type, "ok") == 0) {
        event.type = GuiRemoteEventOk;
    } else if(strcmp(type, "change") == 0) {
        event.type = GuiRemoteEventChange;
    } else if(strcmp(type, "text") == 0) {
        event.type = GuiRemoteEventText;
        strlcpy(event.text, json_get_string(request->args, "v", ""), sizeof(event.text));
    } else if(strcmp(type, "button") == 0) {
        event.type = GuiRemoteEventButton;
        const char* button = json_get_string(request->args, "b", "center");
        event.button = strcmp(button, "left") == 0  ? GuiButtonLeft :
                       strcmp(button, "right") == 0 ? GuiButtonRight :
                                                      GuiButtonCenter;
    } else {
        rpc_send_error(rpc, request, "bad event");
        return;
    }

    furi_mutex_acquire(gui->mutex, FuriWaitForever);
    if(gui->attached) {
        gui->target.post_event(gui->target.context, &event);
    }
    furi_mutex_release(gui->mutex);
    rpc_send_ok(rpc, request);
}

/* gui.sync: the phone (re)linked and wants whatever is on screen now. */
static void gui_rpc_sync(Rpc* rpc, const RpcRequest* request, void* context) {
    Gui* gui = context;
    rpc_send_ok(rpc, request);
    furi_mutex_acquire(gui->mutex, FuriWaitForever);
    const bool attached = gui->attached;
    if(attached) {
        gui->target.request_update(gui->target.context);
    }
    furi_mutex_release(gui->mutex);
    if(!attached) {
        gui_send_view(gui, 0, NULL, NULL);
    }
}

int32_t gui_srv(void* p) {
    UNUSED(p);
    Gui* gui = calloc(1, sizeof(Gui));
    furi_check(gui);
    gui->mutex = furi_mutex_alloc(FuriMutexTypeNormal);
    gui->rpc = furi_record_open(RECORD_RPC);
    rpc_add_handler(gui->rpc, "gui.event", gui_rpc_event, gui);
    rpc_add_handler(gui->rpc, "gui.sync", gui_rpc_sync, gui);
    furi_record_create(RECORD_GUI, gui);
    FURI_LOG_I(TAG, "Started");

    /* Everything this service does happens in its callers' threads. */
    for(;;) {
        furi_delay_ms(60000);
    }
    return 0;
}
