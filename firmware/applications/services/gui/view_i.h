#pragma once

#include "view.h"

/* Internal to the gui service: shared between view.c and view_dispatcher.c. */

typedef void (*ViewUpdateCallback)(View* view, void* context);

struct View {
    GuiSerializeCallback serialize_callback;
    ViewEventCallback event_callback;
    ViewNavigationCallback previous_callback;
    ViewCallback enter_callback;
    ViewCallback exit_callback;
    void* context;

    ViewUpdateCallback update_callback; /* installed by the view dispatcher */
    void* update_context;
};

void view_set_update_callback(View* view, ViewUpdateCallback callback, void* context);
