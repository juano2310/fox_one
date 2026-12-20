#include "popup.h"

struct Popup {
    View* view;
    FuriString* header;
    FuriString* text;
    PopupIcon icon;
    PopupCallback callback;
    void* context;
    FuriTimer* timer;
    uint32_t timeout_ms;
    bool timeout_enabled;
};

static void popup_serialize(JsonWriter* json, void* context) {
    Popup* popup = context;
    json_object_begin(json);
    json_kv_string(json, "type", "popup");
    json_kv_string(json, "header", furi_string_get_cstr(popup->header));
    json_kv_string(json, "text", furi_string_get_cstr(popup->text));
    json_kv_string(
        json,
        "icon",
        popup->icon == PopupIconOk ? "ok" : popup->icon == PopupIconError ? "error" : "info");
    json_object_end(json);
}

static void popup_timer_callback(void* context) {
    Popup* popup = context;
    if(popup->callback) {
        popup->callback(popup->context);
    }
}

static bool popup_event(const GuiRemoteEvent* event, void* context) {
    Popup* popup = context;
    if(event->type != GuiRemoteEventOk) {
        return false;
    }
    furi_timer_stop(popup->timer);
    if(popup->callback) {
        popup->callback(popup->context);
    }
    return true;
}

static void popup_enter(void* context) {
    Popup* popup = context;
    if(popup->timeout_enabled && popup->timeout_ms > 0) {
        furi_timer_start(popup->timer, popup->timeout_ms);
    }
}

static void popup_exit(void* context) {
    Popup* popup = context;
    furi_timer_stop(popup->timer);
}

Popup* popup_alloc(void) {
    Popup* popup = calloc(1, sizeof(Popup));
    furi_check(popup);
    popup->header = furi_string_alloc();
    popup->text = furi_string_alloc();
    popup->timer = furi_timer_alloc(popup_timer_callback, FuriTimerTypeOnce, popup);
    popup->timeout_ms = 1500;
    popup->view = view_alloc();
    view_set_context(popup->view, popup);
    view_set_serialize_callback(popup->view, popup_serialize);
    view_set_event_callback(popup->view, popup_event);
    view_set_enter_callback(popup->view, popup_enter);
    view_set_exit_callback(popup->view, popup_exit);
    return popup;
}

void popup_free(Popup* popup) {
    furi_check(popup);
    furi_timer_stop(popup->timer);
    furi_timer_free(popup->timer);
    furi_string_free(popup->header);
    furi_string_free(popup->text);
    view_free(popup->view);
    free(popup);
}

View* popup_get_view(Popup* popup) {
    furi_check(popup);
    return popup->view;
}

void popup_set_callback(Popup* popup, PopupCallback callback) {
    furi_check(popup);
    popup->callback = callback;
}

void popup_set_context(Popup* popup, void* context) {
    furi_check(popup);
    popup->context = context;
}

void popup_set_header(Popup* popup, const char* text) {
    furi_check(popup);
    furi_string_set(popup->header, text);
    view_commit(popup->view);
}

void popup_set_text(Popup* popup, const char* text) {
    furi_check(popup);
    furi_string_set(popup->text, text);
    view_commit(popup->view);
}

void popup_set_icon(Popup* popup, PopupIcon icon) {
    furi_check(popup);
    popup->icon = icon;
    view_commit(popup->view);
}

void popup_set_timeout(Popup* popup, uint32_t timeout_in_ms) {
    furi_check(popup);
    popup->timeout_ms = timeout_in_ms;
}

void popup_enable_timeout(Popup* popup) {
    furi_check(popup);
    popup->timeout_enabled = true;
}

void popup_disable_timeout(Popup* popup) {
    furi_check(popup);
    popup->timeout_enabled = false;
}

void popup_reset(Popup* popup) {
    furi_check(popup);
    furi_timer_stop(popup->timer);
    furi_string_reset(popup->header);
    furi_string_reset(popup->text);
    popup->icon = PopupIconInfo;
    popup->callback = NULL;
    popup->context = NULL;
    popup->timeout_enabled = false;
    view_commit(popup->view);
}
