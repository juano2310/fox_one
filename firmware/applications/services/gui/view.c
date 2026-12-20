#include "view_i.h"

View* view_alloc(void) {
    View* view = calloc(1, sizeof(View));
    furi_check(view);
    return view;
}

void view_free(View* view) {
    furi_check(view);
    free(view);
}

void view_set_context(View* view, void* context) {
    furi_check(view);
    view->context = context;
}

void view_set_serialize_callback(View* view, GuiSerializeCallback callback) {
    furi_check(view);
    view->serialize_callback = callback;
}

void view_set_event_callback(View* view, ViewEventCallback callback) {
    furi_check(view);
    view->event_callback = callback;
}

void view_set_previous_callback(View* view, ViewNavigationCallback callback) {
    furi_check(view);
    view->previous_callback = callback;
}

void view_set_enter_callback(View* view, ViewCallback callback) {
    furi_check(view);
    view->enter_callback = callback;
}

void view_set_exit_callback(View* view, ViewCallback callback) {
    furi_check(view);
    view->exit_callback = callback;
}

void view_set_update_callback(View* view, ViewUpdateCallback callback, void* context) {
    furi_check(view);
    view->update_callback = callback;
    view->update_context = context;
}

void view_commit(View* view) {
    furi_check(view);
    if(view->update_callback) {
        view->update_callback(view, view->update_context);
    }
}
