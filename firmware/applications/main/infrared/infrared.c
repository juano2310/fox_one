#include <stdio.h>
#include <string.h>

#include <furi.h>
#include <furi_hal.h>
#include <gui/gui.h>
#include <gui/modules/dialog_ex.h>
#include <gui/modules/loading.h>
#include <gui/modules/popup.h>
#include <gui/modules/submenu.h>
#include <gui/modules/text_input.h>
#include <gui/scene_manager.h>
#include <gui/view_dispatcher.h>
#include <infrared/infrared_signal.h>
#include <notification/notification.h>
#include <storage/storage.h>

/* Infrared: learn the buttons of a remote, keep them in a remote file on the
 * card (/ext/infrared/<name>.ir, the same format Flipper uses) and send them.
 * NEC, extended NEC and Samsung32 are decoded; anything else is kept and sent
 * as raw timings. */

#define INFRARED_FOLDER "infrared"
#define INFRARED_EXTENSION ".ir"
#define INFRARED_REMOTES_MAX 24
#define INFRARED_BUTTONS_MAX 32
#define INFRARED_CAPTURE_MAX (INFRARED_RAW_MAX + 8)
#define INFRARED_TICK_MS 100

typedef enum {
    InfraredViewSubmenu,
    InfraredViewDialogEx,
    InfraredViewTextInput,
    InfraredViewPopup,
    InfraredViewLoading,
} InfraredView;

#define INFRARED_SCENES(X) \
    X(start, Start)        \
    X(learn, Learn)        \
    X(learned, Learned)    \
    X(button_name, ButtonName) \
    X(remote_name, RemoteName) \
    X(remotes, Remotes)    \
    X(remote, Remote)      \
    X(delete, Delete)      \
    X(done, Done)

typedef enum {
#define X(name, id) InfraredScene##id,
    INFRARED_SCENES(X)
#undef X
    InfraredSceneNum,
} InfraredScene;

typedef enum {
    /* Low values are submenu indexes. */
    InfraredCustomEventDialogLeft = 100,
    InfraredCustomEventDialogCenter,
    InfraredCustomEventDialogRight,
    InfraredCustomEventTextDone,
    InfraredCustomEventPopupDone,
    InfraredCustomEventAddButton,
    InfraredCustomEventDeleteRemote,
} InfraredCustomEvent;

typedef struct {
    Gui* gui;
    NotificationApp* notifications;
    ViewDispatcher* view_dispatcher;
    SceneManager* scene_manager;
    Submenu* submenu;
    DialogEx* dialog_ex;
    TextInput* text_input;
    Popup* popup;
    Loading* loading;
    FuriString* text;

    InfraredSignal* signal; /* the one just learned, or about to be sent */
    int32_t* capture;
    size_t capture_count;

    char remote[STORAGE_NAME_MAX + 1]; /* the open remote; empty while learning a new one */
    char (*remotes)[STORAGE_NAME_MAX + 1];
    size_t remotes_count;
    char (*buttons)[INFRARED_NAME_MAX + 1];
    int buttons_count;

    bool done_ok;
    uint32_t done_return_scene;
} Infrared;

static void infrared_dialog_callback(DialogExResult result, void* context) {
    Infrared* infrared = context;
    view_dispatcher_send_custom_event(infrared->view_dispatcher, InfraredCustomEventDialogLeft + (uint32_t)result);
}

static void infrared_submenu_callback(void* context, uint32_t index) {
    Infrared* infrared = context;
    view_dispatcher_send_custom_event(infrared->view_dispatcher, index);
}

static void infrared_text_callback(void* context) {
    Infrared* infrared = context;
    view_dispatcher_send_custom_event(infrared->view_dispatcher, InfraredCustomEventTextDone);
}

static void infrared_show_done(Infrared* infrared, bool ok, const char* message, uint32_t return_scene) {
    infrared->done_ok = ok;
    infrared->done_return_scene = return_scene;
    furi_string_set(infrared->text, message);
    scene_manager_next_scene(infrared->scene_manager, InfraredSceneDone);
}

static bool infrared_remote_path(const Infrared* infrared, char* path, size_t size) {
    return storage_build_path(path, size, INFRARED_FOLDER, infrared->remote, INFRARED_EXTENSION);
}

static bool infrared_send(Infrared* infrared) {
    int32_t* timings = malloc(INFRARED_RAW_MAX * sizeof(int32_t));
    furi_check(timings);
    const size_t count = infrared_signal_get_timings(infrared->signal, timings, INFRARED_RAW_MAX);
    const bool raw = infrared->signal->is_raw;
    const bool ok = count > 0 && furi_hal_infrared_tx(
                                     timings,
                                     count,
                                     raw ? infrared->signal->frequency : INFRARED_CARRIER_HZ,
                                     raw ? infrared->signal->duty_percent : INFRARED_DUTY_PERCENT);
    free(timings);
    notification_message(infrared->notifications, ok ? &sequence_single_vibro : &sequence_error);
    return ok;
}

/* ---- scene: start ---- */

enum {
    StartIndexLearn,
    StartIndexRemotes,
};

static void infrared_scene_start_on_enter(void* context) {
    Infrared* infrared = context;
    submenu_reset(infrared->submenu);
    submenu_set_header(infrared->submenu, "Infrared");
    submenu_add_item(infrared->submenu, "Learn new remote", StartIndexLearn, infrared_submenu_callback, infrared);
    submenu_add_item(infrared->submenu, "Saved remotes", StartIndexRemotes, infrared_submenu_callback, infrared);
    view_dispatcher_switch_to_view(infrared->view_dispatcher, InfraredViewSubmenu);
}

static bool infrared_scene_start_on_event(void* context, SceneManagerEvent event) {
    Infrared* infrared = context;
    if(event.type != SceneManagerEventTypeCustom) {
        return false;
    }
    if(event.event == StartIndexLearn) {
        infrared->remote[0] = '\0';
        scene_manager_next_scene(infrared->scene_manager, InfraredSceneLearn);
        return true;
    }
    if(event.event == StartIndexRemotes) {
        scene_manager_next_scene(infrared->scene_manager, InfraredSceneRemotes);
        return true;
    }
    return false;
}

static void infrared_scene_start_on_exit(void* context) {
    Infrared* infrared = context;
    submenu_reset(infrared->submenu);
}

/* ---- scene: learn (collect one signal: timings up to a long silence) ---- */

static void infrared_scene_learn_on_enter(void* context) {
    Infrared* infrared = context;
    infrared->capture_count = 0;
    const bool ok = furi_hal_infrared_rx_start();
    loading_set_text(infrared->loading, ok ? "Point the remote at Fox One and press a button" : "The receiver did not start");
    view_dispatcher_switch_to_view(infrared->view_dispatcher, InfraredViewLoading);
}

static bool infrared_scene_learn_on_event(void* context, SceneManagerEvent event) {
    Infrared* infrared = context;
    if(event.type != SceneManagerEventTypeTick) {
        return false;
    }
    int32_t batch[64];
    for(;;) {
        const size_t count = furi_hal_infrared_rx_read(batch, COUNT_OF(batch), 0);
        if(count == 0) {
            break;
        }
        for(size_t i = 0; i < count; i++) {
            const bool silence = batch[i] <= -FURI_HAL_INFRARED_SILENCE_US;
            if(!silence) {
                if(infrared->capture_count < INFRARED_CAPTURE_MAX) {
                    infrared->capture[infrared->capture_count] = batch[i];
                }
                infrared->capture_count++; /* counts past the limit, so an over-long signal is dropped whole */
                continue;
            }
            const bool usable = infrared->capture_count <= INFRARED_CAPTURE_MAX &&
                                infrared_signal_from_capture(infrared->signal, infrared->capture, infrared->capture_count);
            infrared->capture_count = 0;
            if(usable) {
                notification_message(infrared->notifications, &sequence_success);
                scene_manager_next_scene(infrared->scene_manager, InfraredSceneLearned);
                return true;
            }
        }
    }
    return true;
}

static void infrared_scene_learn_on_exit(void* context) {
    UNUSED(context);
    furi_hal_infrared_rx_stop();
}

/* ---- scene: learned (what was captured: Retry, Send, Save) ---- */

static void infrared_scene_learned_on_enter(void* context) {
    Infrared* infrared = context;
    const InfraredSignal* signal = infrared->signal;
    dialog_ex_reset(infrared->dialog_ex);
    if(signal->is_raw) {
        dialog_ex_set_header(infrared->dialog_ex, "Unknown signal");
        furi_string_printf(infrared->text, "Kept as raw timings\n%u samples", (unsigned)signal->timings_count);
    } else {
        dialog_ex_set_header(infrared->dialog_ex, signal->message.protocol);
        furi_string_printf(
            infrared->text,
            "Address %02lX\nCommand %02lX",
            (unsigned long)signal->message.address,
            (unsigned long)signal->message.command);
    }
    dialog_ex_set_text(infrared->dialog_ex, furi_string_get_cstr(infrared->text));
    dialog_ex_set_left_button_text(infrared->dialog_ex, "Retry");
    dialog_ex_set_center_button_text(infrared->dialog_ex, "Send");
    dialog_ex_set_right_button_text(infrared->dialog_ex, "Save");
    dialog_ex_set_result_callback(infrared->dialog_ex, infrared_dialog_callback);
    dialog_ex_set_context(infrared->dialog_ex, infrared);
    view_dispatcher_switch_to_view(infrared->view_dispatcher, InfraredViewDialogEx);
}

static bool infrared_scene_learned_on_event(void* context, SceneManagerEvent event) {
    Infrared* infrared = context;
    if(event.type != SceneManagerEventTypeCustom) {
        return false;
    }
    switch(event.event) {
    case InfraredCustomEventDialogLeft:
        scene_manager_previous_scene(infrared->scene_manager);
        return true;
    case InfraredCustomEventDialogCenter:
        if(!infrared_send(infrared)) {
            infrared_show_done(infrared, false, "Could not send", InfraredSceneLearned);
        }
        return true;
    case InfraredCustomEventDialogRight:
        scene_manager_next_scene(infrared->scene_manager, InfraredSceneButtonName);
        return true;
    default:
        return false;
    }
}

static void infrared_scene_learned_on_exit(void* context) {
    Infrared* infrared = context;
    dialog_ex_reset(infrared->dialog_ex);
}

/* ---- scenes: button name, then (for a new remote) remote name, then save ---- */

static void infrared_save(Infrared* infrared) {
    char path[STORAGE_PATH_MAX];
    const bool ok = infrared_remote_path(infrared, path, sizeof(path)) && storage_ensure_folder(INFRARED_FOLDER) &&
                    infrared_file_append(path, infrared->signal);
    if(!ok) {
        infrared_show_done(infrared, false, "Could not write to the SD card", InfraredSceneLearned);
        return;
    }
    /* Leave the learning scenes behind: Back from the remote should not replay them. */
    scene_manager_search_and_switch_to_previous_scene(infrared->scene_manager, InfraredSceneStart);
    scene_manager_next_scene(infrared->scene_manager, InfraredSceneRemote);
}

static void infrared_scene_button_name_on_enter(void* context) {
    Infrared* infrared = context;
    strlcpy(infrared->signal->name, "Power", sizeof(infrared->signal->name));
    text_input_reset(infrared->text_input);
    text_input_set_header_text(infrared->text_input, "Name the button");
    text_input_set_result_callback(
        infrared->text_input, infrared_text_callback, infrared, infrared->signal->name, sizeof(infrared->signal->name), false);
    view_dispatcher_switch_to_view(infrared->view_dispatcher, InfraredViewTextInput);
}

static bool infrared_scene_button_name_on_event(void* context, SceneManagerEvent event) {
    Infrared* infrared = context;
    if(event.type != SceneManagerEventTypeCustom || event.event != InfraredCustomEventTextDone) {
        return false;
    }
    char* name = infrared->signal->name;
    if(name[0] == '\0' || strpbrk(name, ":\r\n")) {
        infrared_show_done(infrared, false, "That name cannot be used", InfraredSceneLearned);
    } else if(infrared->remote[0] == '\0') {
        scene_manager_next_scene(infrared->scene_manager, InfraredSceneRemoteName);
    } else {
        infrared_save(infrared);
    }
    return true;
}

static void infrared_scene_button_name_on_exit(void* context) {
    Infrared* infrared = context;
    text_input_reset(infrared->text_input);
}

static void infrared_scene_remote_name_on_enter(void* context) {
    Infrared* infrared = context;
    strlcpy(infrared->remote, "Remote", sizeof(infrared->remote));
    text_input_reset(infrared->text_input);
    text_input_set_header_text(infrared->text_input, "Name the remote");
    text_input_set_result_callback(
        infrared->text_input, infrared_text_callback, infrared, infrared->remote, sizeof(infrared->remote), false);
    view_dispatcher_switch_to_view(infrared->view_dispatcher, InfraredViewTextInput);
}

static bool infrared_scene_remote_name_on_event(void* context, SceneManagerEvent event) {
    Infrared* infrared = context;
    if(event.type == SceneManagerEventTypeBack) {
        infrared->remote[0] = '\0'; /* still a new remote */
        return false;
    }
    if(event.type != SceneManagerEventTypeCustom || event.event != InfraredCustomEventTextDone) {
        return false;
    }
    char path[STORAGE_PATH_MAX];
    if(!infrared_remote_path(infrared, path, sizeof(path))) {
        infrared->remote[0] = '\0';
        infrared_show_done(infrared, false, "That name cannot be used", InfraredSceneLearned);
    } else if(storage_file_exists(path)) {
        infrared->remote[0] = '\0';
        infrared_show_done(infrared, false, "A remote with that name exists", InfraredSceneLearned);
    } else {
        infrared_save(infrared);
    }
    return true;
}

static void infrared_scene_remote_name_on_exit(void* context) {
    Infrared* infrared = context;
    text_input_reset(infrared->text_input);
}

/* ---- scene: remotes (the files on the card) ---- */

static void infrared_scene_remotes_on_enter(void* context) {
    Infrared* infrared = context;
    infrared->remotes_count =
        storage_list_files(INFRARED_FOLDER, INFRARED_EXTENSION, infrared->remotes, INFRARED_REMOTES_MAX);
    if(infrared->remotes_count == 0) {
        dialog_ex_reset(infrared->dialog_ex);
        dialog_ex_set_header(infrared->dialog_ex, "Saved remotes");
        dialog_ex_set_text(infrared->dialog_ex, "No remotes yet. Learn one, or copy .ir files to /infrared on the SD card.");
        dialog_ex_set_center_button_text(infrared->dialog_ex, "OK");
        dialog_ex_set_result_callback(infrared->dialog_ex, infrared_dialog_callback);
        dialog_ex_set_context(infrared->dialog_ex, infrared);
        view_dispatcher_switch_to_view(infrared->view_dispatcher, InfraredViewDialogEx);
        return;
    }
    submenu_reset(infrared->submenu);
    submenu_set_header(infrared->submenu, "Saved remotes");
    for(size_t i = 0; i < infrared->remotes_count; i++) {
        submenu_add_item(infrared->submenu, infrared->remotes[i], (uint32_t)i, infrared_submenu_callback, infrared);
    }
    view_dispatcher_switch_to_view(infrared->view_dispatcher, InfraredViewSubmenu);
}

static bool infrared_scene_remotes_on_event(void* context, SceneManagerEvent event) {
    Infrared* infrared = context;
    if(event.type != SceneManagerEventTypeCustom) {
        return false;
    }
    if(event.event == InfraredCustomEventDialogCenter) {
        scene_manager_previous_scene(infrared->scene_manager);
        return true;
    }
    if(event.event >= infrared->remotes_count) {
        return false;
    }
    strlcpy(infrared->remote, infrared->remotes[event.event], sizeof(infrared->remote));
    scene_manager_next_scene(infrared->scene_manager, InfraredSceneRemote);
    return true;
}

static void infrared_scene_remotes_on_exit(void* context) {
    Infrared* infrared = context;
    submenu_reset(infrared->submenu);
    dialog_ex_reset(infrared->dialog_ex);
}

/* ---- scene: remote (its buttons; picking one sends it) ---- */

static void infrared_scene_remote_on_enter(void* context) {
    Infrared* infrared = context;
    char path[STORAGE_PATH_MAX];
    infrared->buttons_count = infrared_remote_path(infrared, path, sizeof(path)) ?
                                  infrared_file_list(path, infrared->buttons, INFRARED_BUTTONS_MAX) :
                                  -1;
    submenu_reset(infrared->submenu);
    submenu_set_header(infrared->submenu, infrared->remote);
    for(int i = 0; i < infrared->buttons_count; i++) {
        submenu_add_item(infrared->submenu, infrared->buttons[i], (uint32_t)i, infrared_submenu_callback, infrared);
    }
    if(infrared->buttons_count >= 0 && infrared->buttons_count < INFRARED_BUTTONS_MAX) {
        submenu_add_item(infrared->submenu, "+ Learn a button", InfraredCustomEventAddButton, infrared_submenu_callback, infrared);
    }
    submenu_add_item(infrared->submenu, "Delete remote", InfraredCustomEventDeleteRemote, infrared_submenu_callback, infrared);
    view_dispatcher_switch_to_view(infrared->view_dispatcher, InfraredViewSubmenu);
    if(infrared->buttons_count < 0) {
        infrared_show_done(infrared, false, "This file is not a remote", InfraredSceneRemotes);
    }
}

static bool infrared_scene_remote_on_event(void* context, SceneManagerEvent event) {
    Infrared* infrared = context;
    if(event.type != SceneManagerEventTypeCustom) {
        return false;
    }
    if(event.event == InfraredCustomEventAddButton) {
        scene_manager_next_scene(infrared->scene_manager, InfraredSceneLearn);
        return true;
    }
    if(event.event == InfraredCustomEventDeleteRemote) {
        scene_manager_next_scene(infrared->scene_manager, InfraredSceneDelete);
        return true;
    }
    if((int)event.event >= infrared->buttons_count) {
        return false;
    }
    char path[STORAGE_PATH_MAX];
    if(!infrared_remote_path(infrared, path, sizeof(path)) || !infrared_file_read(path, event.event, infrared->signal)) {
        /* A button of a protocol this firmware does not encode yet, or a damaged entry. */
        infrared_show_done(infrared, false, "This button cannot be read", InfraredSceneRemote);
    } else if(!infrared_send(infrared)) {
        infrared_show_done(infrared, false, "This button's protocol is not supported yet", InfraredSceneRemote);
    }
    return true;
}

static void infrared_scene_remote_on_exit(void* context) {
    Infrared* infrared = context;
    submenu_reset(infrared->submenu);
}

/* ---- scene: delete ---- */

static void infrared_scene_delete_on_enter(void* context) {
    Infrared* infrared = context;
    dialog_ex_reset(infrared->dialog_ex);
    dialog_ex_set_header(infrared->dialog_ex, "Delete remote?");
    dialog_ex_set_text(infrared->dialog_ex, infrared->remote);
    dialog_ex_set_left_button_text(infrared->dialog_ex, "Cancel");
    dialog_ex_set_right_button_text(infrared->dialog_ex, "Delete");
    dialog_ex_set_result_callback(infrared->dialog_ex, infrared_dialog_callback);
    dialog_ex_set_context(infrared->dialog_ex, infrared);
    view_dispatcher_switch_to_view(infrared->view_dispatcher, InfraredViewDialogEx);
}

static bool infrared_scene_delete_on_event(void* context, SceneManagerEvent event) {
    Infrared* infrared = context;
    if(event.type != SceneManagerEventTypeCustom) {
        return false;
    }
    if(event.event == InfraredCustomEventDialogLeft) {
        scene_manager_previous_scene(infrared->scene_manager);
        return true;
    }
    if(event.event == InfraredCustomEventDialogRight) {
        char path[STORAGE_PATH_MAX];
        const bool ok = infrared_remote_path(infrared, path, sizeof(path)) && storage_remove(path);
        /* The remote may have been opened from the list or straight after learning it. */
        infrared_show_done(infrared, ok, ok ? "Deleted" : "Could not delete", InfraredSceneStart);
        return true;
    }
    return false;
}

static void infrared_scene_delete_on_exit(void* context) {
    Infrared* infrared = context;
    dialog_ex_reset(infrared->dialog_ex);
}

/* ---- scene: done (a short message that closes by itself) ---- */

static void infrared_scene_done_popup_callback(void* context) {
    Infrared* infrared = context;
    view_dispatcher_send_custom_event(infrared->view_dispatcher, InfraredCustomEventPopupDone);
}

static void infrared_scene_done_on_enter(void* context) {
    Infrared* infrared = context;
    popup_reset(infrared->popup);
    popup_set_header(infrared->popup, infrared->done_ok ? "Done" : "Problem");
    popup_set_text(infrared->popup, furi_string_get_cstr(infrared->text));
    popup_set_icon(infrared->popup, infrared->done_ok ? PopupIconOk : PopupIconError);
    popup_set_timeout(infrared->popup, infrared->done_ok ? 1200 : 3000);
    popup_enable_timeout(infrared->popup);
    popup_set_callback(infrared->popup, infrared_scene_done_popup_callback);
    popup_set_context(infrared->popup, infrared);
    view_dispatcher_switch_to_view(infrared->view_dispatcher, InfraredViewPopup);
}

static bool infrared_scene_done_on_event(void* context, SceneManagerEvent event) {
    Infrared* infrared = context;
    const bool leave = event.type == SceneManagerEventTypeBack ||
                       (event.type == SceneManagerEventTypeCustom && event.event == InfraredCustomEventPopupDone);
    if(leave &&
       !scene_manager_search_and_switch_to_previous_scene(infrared->scene_manager, infrared->done_return_scene)) {
        scene_manager_previous_scene(infrared->scene_manager);
    }
    return leave;
}

static void infrared_scene_done_on_exit(void* context) {
    Infrared* infrared = context;
    popup_reset(infrared->popup);
}

/* ---- scene table ---- */

static const AppSceneOnEnterCallback infrared_on_enter_handlers[InfraredSceneNum] = {
#define X(name, id) [InfraredScene##id] = infrared_scene_##name##_on_enter,
    INFRARED_SCENES(X)
#undef X
};

static const AppSceneOnEventCallback infrared_on_event_handlers[InfraredSceneNum] = {
#define X(name, id) [InfraredScene##id] = infrared_scene_##name##_on_event,
    INFRARED_SCENES(X)
#undef X
};

static const AppSceneOnExitCallback infrared_on_exit_handlers[InfraredSceneNum] = {
#define X(name, id) [InfraredScene##id] = infrared_scene_##name##_on_exit,
    INFRARED_SCENES(X)
#undef X
};

static const SceneManagerHandlers infrared_scene_handlers = {
    .on_enter_handlers = infrared_on_enter_handlers,
    .on_event_handlers = infrared_on_event_handlers,
    .on_exit_handlers = infrared_on_exit_handlers,
    .scene_num = InfraredSceneNum,
};

/* ---- application ---- */

static bool infrared_custom_event_callback(void* context, uint32_t event) {
    Infrared* infrared = context;
    return scene_manager_handle_custom_event(infrared->scene_manager, event);
}

static bool infrared_back_event_callback(void* context) {
    Infrared* infrared = context;
    return scene_manager_handle_back_event(infrared->scene_manager);
}

static void infrared_tick_event_callback(void* context) {
    Infrared* infrared = context;
    scene_manager_handle_tick_event(infrared->scene_manager);
}

int32_t infrared_app(void* p) {
    UNUSED(p);
    Infrared* infrared = calloc(1, sizeof(Infrared));
    furi_check(infrared);
    infrared->signal = calloc(1, sizeof(InfraredSignal));
    infrared->capture = calloc(INFRARED_CAPTURE_MAX, sizeof(int32_t));
    infrared->remotes = calloc(INFRARED_REMOTES_MAX, sizeof(infrared->remotes[0]));
    infrared->buttons = calloc(INFRARED_BUTTONS_MAX, sizeof(infrared->buttons[0]));
    furi_check(infrared->signal && infrared->capture && infrared->remotes && infrared->buttons);
    infrared->text = furi_string_alloc();
    infrared->gui = furi_record_open(RECORD_GUI);
    infrared->notifications = furi_record_open(RECORD_NOTIFICATION);

    infrared->view_dispatcher = view_dispatcher_alloc();
    infrared->scene_manager = scene_manager_alloc(&infrared_scene_handlers, infrared);
    view_dispatcher_set_event_callback_context(infrared->view_dispatcher, infrared);
    view_dispatcher_set_custom_event_callback(infrared->view_dispatcher, infrared_custom_event_callback);
    view_dispatcher_set_navigation_event_callback(infrared->view_dispatcher, infrared_back_event_callback);
    view_dispatcher_set_tick_event_callback(infrared->view_dispatcher, infrared_tick_event_callback, INFRARED_TICK_MS);

    infrared->submenu = submenu_alloc();
    infrared->dialog_ex = dialog_ex_alloc();
    infrared->text_input = text_input_alloc();
    infrared->popup = popup_alloc();
    infrared->loading = loading_alloc();
    view_dispatcher_add_view(infrared->view_dispatcher, InfraredViewSubmenu, submenu_get_view(infrared->submenu));
    view_dispatcher_add_view(infrared->view_dispatcher, InfraredViewDialogEx, dialog_ex_get_view(infrared->dialog_ex));
    view_dispatcher_add_view(infrared->view_dispatcher, InfraredViewTextInput, text_input_get_view(infrared->text_input));
    view_dispatcher_add_view(infrared->view_dispatcher, InfraredViewPopup, popup_get_view(infrared->popup));
    view_dispatcher_add_view(infrared->view_dispatcher, InfraredViewLoading, loading_get_view(infrared->loading));
    view_dispatcher_attach_to_gui(infrared->view_dispatcher, infrared->gui, ViewDispatcherTypeFullscreen);

    scene_manager_next_scene(infrared->scene_manager, InfraredSceneStart);
    view_dispatcher_run(infrared->view_dispatcher);

    scene_manager_stop(infrared->scene_manager);
    furi_hal_infrared_rx_stop();
    for(uint32_t view = InfraredViewSubmenu; view <= InfraredViewLoading; view++) {
        view_dispatcher_remove_view(infrared->view_dispatcher, view);
    }
    submenu_free(infrared->submenu);
    dialog_ex_free(infrared->dialog_ex);
    text_input_free(infrared->text_input);
    popup_free(infrared->popup);
    loading_free(infrared->loading);
    scene_manager_free(infrared->scene_manager);
    view_dispatcher_free(infrared->view_dispatcher);
    furi_record_close(RECORD_NOTIFICATION);
    furi_record_close(RECORD_GUI);
    furi_string_free(infrared->text);
    free(infrared->buttons);
    free(infrared->remotes);
    free(infrared->capture);
    free(infrared->signal);
    free(infrared);
    return 0;
}
