#pragma once

#include "view.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Holds an application's views, shows one of them, and runs the
 * application's event loop. Same role and nearly the same API as on a
 * Flipper.
 */
typedef struct ViewDispatcher ViewDispatcher;

typedef enum {
    ViewDispatcherTypeFullscreen, /* the only kind: the phone shows one view at a time */
} ViewDispatcherType;

typedef bool (*ViewDispatcherCustomEventCallback)(void* context, uint32_t event);
typedef bool (*ViewDispatcherNavigationEventCallback)(void* context);
typedef void (*ViewDispatcherTickEventCallback)(void* context);

ViewDispatcher* view_dispatcher_alloc(void);

/** Free the dispatcher. Remove every view first. Detaches from the gui. */
void view_dispatcher_free(ViewDispatcher* view_dispatcher);

void view_dispatcher_set_event_callback_context(ViewDispatcher* view_dispatcher, void* context);
void view_dispatcher_set_custom_event_callback(ViewDispatcher* view_dispatcher, ViewDispatcherCustomEventCallback callback);
void view_dispatcher_set_navigation_event_callback(
    ViewDispatcher* view_dispatcher,
    ViewDispatcherNavigationEventCallback callback);

/** Call `callback` every `period_ms` while the loop runs. */
void view_dispatcher_set_tick_event_callback(
    ViewDispatcher* view_dispatcher,
    ViewDispatcherTickEventCallback callback,
    uint32_t period_ms);

void view_dispatcher_add_view(ViewDispatcher* view_dispatcher, uint32_t view_id, View* view);
void view_dispatcher_remove_view(ViewDispatcher* view_dispatcher, uint32_t view_id);

/** Show a view. Call from the application's thread. */
void view_dispatcher_switch_to_view(ViewDispatcher* view_dispatcher, uint32_t view_id);

/** Queue a custom event for the application's thread. Safe from any thread. */
void view_dispatcher_send_custom_event(ViewDispatcher* view_dispatcher, uint32_t event);

void view_dispatcher_attach_to_gui(ViewDispatcher* view_dispatcher, Gui* gui, ViewDispatcherType type);

/** Run the event loop until view_dispatcher_stop(). */
void view_dispatcher_run(ViewDispatcher* view_dispatcher);

/** Make view_dispatcher_run() return. Safe from any thread. */
void view_dispatcher_stop(ViewDispatcher* view_dispatcher);

#ifdef __cplusplus
}
#endif
