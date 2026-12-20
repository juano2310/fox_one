#pragma once

#include <furi.h>
#include <toolbox/json_writer.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * The GUI service.
 *
 * On a Flipper this service owns a 128x64 canvas and five keys. This device
 * has neither, so the service is a relay: a view describes itself as JSON,
 * the description goes to the phone through the rpc service, and what the
 * user does there comes back as a GuiRemoteEvent.
 *
 * Applications do not call this file directly. They use ViewDispatcher,
 * SceneManager and the view modules, exactly as on a Flipper.
 */
#define RECORD_GUI "gui"

typedef struct Gui Gui;

typedef enum {
    GuiRemoteEventSelect, /* an item was chosen: index */
    GuiRemoteEventBack, /* the Back key */
    GuiRemoteEventOk, /* the view was acknowledged (popup) */
    GuiRemoteEventButton, /* a dialog button: button */
    GuiRemoteEventText, /* text was entered: text */
    GuiRemoteEventChange, /* a list value was changed: index, choice */
} GuiRemoteEventType;

typedef enum {
    GuiButtonLeft,
    GuiButtonCenter,
    GuiButtonRight,
} GuiButton;

#define GUI_REMOTE_TEXT_MAX 128

typedef struct {
    uint32_t vid; /* the view the phone was showing when the user acted */
    uint32_t seq; /* numbers the input; pass it to gui_input_done() once handled */
    GuiRemoteEventType type;
    int32_t index;
    int32_t choice;
    GuiButton button;
    char text[GUI_REMOTE_TEXT_MAX + 1];
} GuiRemoteEvent;

/** Writes one JSON object describing a view. */
typedef void (*GuiSerializeCallback)(JsonWriter* json, void* context);

/**
 * How the GUI service reaches the foreground application. A ViewDispatcher
 * fills this in when it attaches. All three functions are called from other
 * threads and must only queue work for the application's own thread.
 */
typedef struct {
    bool (*post_event)(void* context, const GuiRemoteEvent* event); /* false: no room, input lost */
    void (*request_update)(void* context); /* send the current view again */
    void (*request_stop)(void* context); /* close the application */
    void* context;
} GuiRemoteTarget;

/** Make `target` the foreground application. One at a time. */
void gui_attach(Gui* gui, const GuiRemoteTarget* target);

/** Remove the foreground application and clear the phone's screen. */
void gui_detach(Gui* gui, void* context);

/** Send a view to the phone. `serialize` NULL means "nothing on screen". */
void gui_send_view(Gui* gui, uint32_t vid, GuiSerializeCallback serialize, void* context);

/**
 * Used by the ViewDispatcher: input `seq` has been handled. Every view sent
 * from now on says so (its "in" field), which is how the phone knows an input
 * took effect even when the screen looks the same afterwards.
 */
void gui_input_done(Gui* gui, uint32_t seq);

/** Used by the loader: the id reported to the phone with every view. */
void gui_set_app_id(Gui* gui, const char* appid);

/**
 * Used by the loader: ask the foreground application to close. Returns false
 * when no application is attached yet; the request is then kept and delivered
 * as soon as one attaches, until gui_set_app_id() is called again.
 */
bool gui_request_stop(Gui* gui);

#ifdef __cplusplus
}
#endif
