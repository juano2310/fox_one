#pragma once

#include "gui.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * A View is one screen of an application. On a Flipper it has a draw and an
 * input callback; here it has a serialize callback (describe yourself as
 * JSON) and an event callback (the user did something on the phone).
 *
 * Applications rarely build views by hand: the modules in gui/modules
 * (submenu, dialog_ex, popup, ...) are ready-made views.
 */
typedef struct View View;

/** Returned by a previous-callback to close the application. */
#define VIEW_NONE 0xFFFFFFFFu
/** Returned by a previous-callback to stay on the current view. */
#define VIEW_IGNORE 0xFFFFFFFEu

/** Handle an event from the phone. Return true if it was consumed. */
typedef bool (*ViewEventCallback)(const GuiRemoteEvent* event, void* context);

/** Back was pressed: return the id of the view to show, VIEW_NONE or VIEW_IGNORE. */
typedef uint32_t (*ViewNavigationCallback)(void* context);

typedef void (*ViewCallback)(void* context);

View* view_alloc(void);
void view_free(View* view);

void view_set_context(View* view, void* context);
void view_set_serialize_callback(View* view, GuiSerializeCallback callback);
void view_set_event_callback(View* view, ViewEventCallback callback);
void view_set_previous_callback(View* view, ViewNavigationCallback callback);
void view_set_enter_callback(View* view, ViewCallback callback);
void view_set_exit_callback(View* view, ViewCallback callback);

/**
 * The content of the view changed: send it to the phone again. Safe to call
 * from any thread; does nothing while the view is not on screen.
 */
void view_commit(View* view);

#ifdef __cplusplus
}
#endif
