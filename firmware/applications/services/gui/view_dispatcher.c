#include "view_dispatcher.h"

#include "view_i.h"

#define TAG "ViewDispatcher"

#define VIEW_DISPATCHER_MAX_VIEWS 16
#define VIEW_DISPATCHER_QUEUE_LENGTH 8

typedef enum {
    ViewDispatcherMessageStop,
    ViewDispatcherMessageCustom,
    ViewDispatcherMessageRemote,
    ViewDispatcherMessageUpdate,
} ViewDispatcherMessageType;

typedef struct {
    ViewDispatcherMessageType type;
    uint32_t custom;
    GuiRemoteEvent remote;
} ViewDispatcherMessage;

typedef struct {
    uint32_t id;
    View* view;
} ViewDispatcherEntry;

struct ViewDispatcher {
    Gui* gui;
    FuriMessageQueue* queue;
    ViewDispatcherEntry views[VIEW_DISPATCHER_MAX_VIEWS];
    size_t view_count;
    View* current;
    uint32_t vid; /* changes on every switch; the phone echoes it with its events */
    bool dirty; /* the current view must be sent */
    volatile bool update_queued;

    ViewDispatcherCustomEventCallback custom_event_callback;
    ViewDispatcherNavigationEventCallback navigation_event_callback;
    ViewDispatcherTickEventCallback tick_event_callback;
    uint32_t tick_period_ms;
    void* event_context;
};

static View* view_dispatcher_find(ViewDispatcher* vd, uint32_t view_id) {
    for(size_t i = 0; i < vd->view_count; i++) {
        if(vd->views[i].id == view_id) {
            return vd->views[i].view;
        }
    }
    return NULL;
}

/* ---- entry points used from other threads: they only queue messages ---- */

static void view_dispatcher_queue_update(ViewDispatcher* vd) {
    if(vd->update_queued) {
        return; /* one pending request is enough */
    }
    vd->update_queued = true;
    const ViewDispatcherMessage message = {.type = ViewDispatcherMessageUpdate};
    if(furi_message_queue_put(vd->queue, &message, 0) != FuriStatusOk) {
        vd->update_queued = false;
    }
}

static void view_dispatcher_view_updated(View* view, void* context) {
    ViewDispatcher* vd = context;
    if(view == vd->current) {
        view_dispatcher_queue_update(vd);
    }
}

static bool view_dispatcher_remote_post(void* context, const GuiRemoteEvent* event) {
    ViewDispatcher* vd = context;
    ViewDispatcherMessage message = {.type = ViewDispatcherMessageRemote};
    message.remote = *event;
    if(furi_message_queue_put(vd->queue, &message, 100) != FuriStatusOk) {
        FURI_LOG_W(TAG, "Event queue full, input dropped");
        return false;
    }
    return true;
}

static void view_dispatcher_remote_update(void* context) {
    view_dispatcher_queue_update(context);
}

static void view_dispatcher_remote_stop(void* context) {
    view_dispatcher_stop(context);
}

/* ---- application thread ---- */

ViewDispatcher* view_dispatcher_alloc(void) {
    ViewDispatcher* vd = calloc(1, sizeof(ViewDispatcher));
    furi_check(vd);
    vd->queue = furi_message_queue_alloc(VIEW_DISPATCHER_QUEUE_LENGTH, sizeof(ViewDispatcherMessage));
    return vd;
}

void view_dispatcher_free(ViewDispatcher* vd) {
    furi_check(vd);
    furi_check(vd->view_count == 0);
    if(vd->gui) {
        gui_detach(vd->gui, vd);
    }
    furi_message_queue_free(vd->queue);
    free(vd);
}

void view_dispatcher_set_event_callback_context(ViewDispatcher* vd, void* context) {
    furi_check(vd);
    vd->event_context = context;
}

void view_dispatcher_set_custom_event_callback(ViewDispatcher* vd, ViewDispatcherCustomEventCallback callback) {
    furi_check(vd);
    vd->custom_event_callback = callback;
}

void view_dispatcher_set_navigation_event_callback(ViewDispatcher* vd, ViewDispatcherNavigationEventCallback callback) {
    furi_check(vd);
    vd->navigation_event_callback = callback;
}

void view_dispatcher_set_tick_event_callback(
    ViewDispatcher* vd,
    ViewDispatcherTickEventCallback callback,
    uint32_t period_ms) {
    furi_check(vd);
    vd->tick_event_callback = callback;
    vd->tick_period_ms = period_ms;
}

void view_dispatcher_add_view(ViewDispatcher* vd, uint32_t view_id, View* view) {
    furi_check(vd && view);
    furi_check(vd->view_count < VIEW_DISPATCHER_MAX_VIEWS);
    furi_check(view_dispatcher_find(vd, view_id) == NULL);
    vd->views[vd->view_count].id = view_id;
    vd->views[vd->view_count].view = view;
    vd->view_count++;
    view_set_update_callback(view, view_dispatcher_view_updated, vd);
}

void view_dispatcher_remove_view(ViewDispatcher* vd, uint32_t view_id) {
    furi_check(vd);
    for(size_t i = 0; i < vd->view_count; i++) {
        if(vd->views[i].id != view_id) {
            continue;
        }
        View* view = vd->views[i].view;
        if(vd->current == view) {
            if(view->exit_callback) {
                view->exit_callback(view->context);
            }
            vd->current = NULL;
        }
        view_set_update_callback(view, NULL, NULL);
        vd->views[i] = vd->views[vd->view_count - 1];
        vd->view_count--;
        return;
    }
    furi_crash("view not found");
}

void view_dispatcher_switch_to_view(ViewDispatcher* vd, uint32_t view_id) {
    furi_check(vd);
    View* next = (view_id == VIEW_NONE) ? NULL : view_dispatcher_find(vd, view_id);
    furi_check(view_id == VIEW_NONE || next);
    if(vd->current && vd->current->exit_callback) {
        vd->current->exit_callback(vd->current->context);
    }
    vd->current = next;
    vd->vid++;
    if(next && next->enter_callback) {
        next->enter_callback(next->context);
    }
    vd->dirty = true;
}

void view_dispatcher_send_custom_event(ViewDispatcher* vd, uint32_t event) {
    furi_check(vd);
    const ViewDispatcherMessage message = {.type = ViewDispatcherMessageCustom, .custom = event};
    if(furi_message_queue_put(vd->queue, &message, 100) != FuriStatusOk) {
        FURI_LOG_W(TAG, "Event queue full, custom event %lu dropped", (unsigned long)event);
    }
}

void view_dispatcher_attach_to_gui(ViewDispatcher* vd, Gui* gui, ViewDispatcherType type) {
    UNUSED(type);
    furi_check(vd && gui);
    furi_check(vd->gui == NULL);
    vd->gui = gui;
    const GuiRemoteTarget target = {
        .post_event = view_dispatcher_remote_post,
        .request_update = view_dispatcher_remote_update,
        .request_stop = view_dispatcher_remote_stop,
        .context = vd,
    };
    gui_attach(gui, &target);
}

void view_dispatcher_stop(ViewDispatcher* vd) {
    furi_check(vd);
    const ViewDispatcherMessage message = {.type = ViewDispatcherMessageStop};
    /* A stop request should not be lost, so this one waits for room. */
    if(furi_message_queue_put(vd->queue, &message, 1000) != FuriStatusOk) {
        FURI_LOG_E(TAG, "Event queue stuck, stop request dropped");
    }
}

static void view_dispatcher_present(ViewDispatcher* vd) {
    vd->dirty = false;
    if(!vd->gui) {
        return;
    }
    if(vd->current && vd->current->serialize_callback) {
        gui_send_view(vd->gui, vd->vid, vd->current->serialize_callback, vd->current->context);
    } else {
        gui_send_view(vd->gui, vd->vid, NULL, NULL);
    }
}

/* Back: the view decides first, then the application, and if neither does the loop ends. */
static bool view_dispatcher_handle_back(ViewDispatcher* vd) {
    if(vd->current && vd->current->previous_callback) {
        const uint32_t view_id = vd->current->previous_callback(vd->current->context);
        if(view_id == VIEW_IGNORE) {
            return true;
        }
        if(view_id == VIEW_NONE) {
            return false;
        }
        view_dispatcher_switch_to_view(vd, view_id);
        return true;
    }
    if(vd->navigation_event_callback) {
        return vd->navigation_event_callback(vd->event_context);
    }
    return false;
}

static bool view_dispatcher_handle_remote(ViewDispatcher* vd, const GuiRemoteEvent* event) {
    if(event->vid != vd->vid) {
        return true; /* meant for a view that is no longer on screen */
    }
    if(event->type == GuiRemoteEventBack) {
        return view_dispatcher_handle_back(vd);
    }
    if(vd->current && vd->current->event_callback) {
        vd->current->event_callback(event, vd->current->context);
    }
    return true;
}

void view_dispatcher_run(ViewDispatcher* vd) {
    furi_check(vd);
    uint32_t last_tick = furi_get_tick();
    bool running = true;
    while(running) {
        if(vd->dirty && furi_message_queue_get_count(vd->queue) == 0) {
            view_dispatcher_present(vd);
        }

        uint32_t timeout = FuriWaitForever;
        if(vd->tick_event_callback && vd->tick_period_ms > 0) {
            const uint32_t elapsed = furi_get_tick() - last_tick;
            timeout = elapsed >= vd->tick_period_ms ? 0 : vd->tick_period_ms - elapsed;
        }

        ViewDispatcherMessage message;
        if(furi_message_queue_get(vd->queue, &message, timeout) != FuriStatusOk) {
            last_tick = furi_get_tick();
            if(vd->tick_event_callback) {
                vd->tick_event_callback(vd->event_context);
            }
            continue;
        }

        switch(message.type) {
        case ViewDispatcherMessageStop:
            running = false;
            break;
        case ViewDispatcherMessageCustom:
            if(vd->custom_event_callback) {
                vd->custom_event_callback(vd->event_context, message.custom);
            }
            break;
        case ViewDispatcherMessageRemote:
            running = view_dispatcher_handle_remote(vd, &message.remote);
            /* The next view tells the phone this input is done, changed screen or not. */
            gui_input_done(vd->gui, message.remote.seq);
            vd->dirty = true;
            break;
        case ViewDispatcherMessageUpdate:
            vd->update_queued = false;
            vd->dirty = true;
            break;
        }
    }
}
