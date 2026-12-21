#include <stdio.h>

#include <furi.h>
#include <furi_hal.h>
#include <gui/gui.h>
#include <gui/modules/dialog_ex.h>
#include <gui/modules/loading.h>
#include <gui/modules/submenu.h>
#include <gui/scene_manager.h>
#include <gui/view_dispatcher.h>
#include <ibutton/ibutton_worker.h>
#include <notification/notification.h>
#include <storage/storage.h>

/* iButton: reads a 1-Wire key, saves it as /ext/ibutton/<name>.ibtn
 * (Flipper's format), writes it to an RW1990/RW2004/TM2004 blank and
 * emulates it to a reader, all through Flipper's iButtonWorker. Small enough
 * that the scenes live in this one file; larger apps split them out (see
 * main/subghz). */

#define IBUTTON_FOLDER "ibutton"
#define IBUTTON_EXTENSION ".ibtn"

typedef enum {
    IButtonViewSubmenu,
    IButtonViewLoading,
    IButtonViewDialogEx,
} IButtonView;

typedef enum {
    IButtonSceneStart,
    IButtonSceneRead,
    IButtonSceneResult,
    IButtonSceneWrite,
    IButtonSceneEmulate,
    IButtonSceneNum,
} IButtonScene;

typedef enum {
    IButtonCustomEventRead,
    IButtonCustomEventReadDone,
    IButtonCustomEventEmulate,
    IButtonCustomEventSave,
    IButtonCustomEventWrite,
    IButtonCustomEventWriteOK,
    IButtonCustomEventEmulated,
} IButtonCustomEvent;

typedef struct {
    Gui* gui;
    NotificationApp* notifications;
    ViewDispatcher* view_dispatcher;
    SceneManager* scene_manager;
    Submenu* submenu;
    Loading* loading;
    DialogEx* dialog_ex;
    FuriString* text;
    FuriString* status;

    iButtonProtocols* protocols;
    iButtonWorker* worker;
    iButtonKey* key;
} IButton;

static const uint8_t* ibutton_rom(IButton* ibutton) {
    iButtonEditableData data;
    ibutton_protocols_get_editable_data(ibutton->protocols, ibutton->key, &data);
    return data.ptr;
}

/* ---- scene: start ---- */

static void ibutton_scene_start_submenu_callback(void* context, uint32_t index) {
    IButton* ibutton = context;
    view_dispatcher_send_custom_event(ibutton->view_dispatcher, index);
}

static void ibutton_scene_start_on_enter(void* context) {
    IButton* ibutton = context;
    submenu_reset(ibutton->submenu);
    submenu_set_header(ibutton->submenu, "iButton");
    submenu_add_item(ibutton->submenu, "Read key", IButtonCustomEventRead, ibutton_scene_start_submenu_callback, ibutton);
    view_dispatcher_switch_to_view(ibutton->view_dispatcher, IButtonViewSubmenu);
}

static bool ibutton_scene_start_on_event(void* context, SceneManagerEvent event) {
    IButton* ibutton = context;
    if(event.type == SceneManagerEventTypeCustom && event.event == IButtonCustomEventRead) {
        scene_manager_next_scene(ibutton->scene_manager, IButtonSceneRead);
        return true;
    }
    return false;
}

static void ibutton_scene_start_on_exit(void* context) {
    IButton* ibutton = context;
    submenu_reset(ibutton->submenu);
}

/* ---- scene: read (the worker polls the contacts) ---- */

static void ibutton_read_callback(void* context) {
    IButton* ibutton = context;
    view_dispatcher_send_custom_event(ibutton->view_dispatcher, IButtonCustomEventReadDone);
}

static void ibutton_scene_read_on_enter(void* context) {
    IButton* ibutton = context;
    loading_set_text(ibutton->loading, "Touch a key to the contacts");
    view_dispatcher_switch_to_view(ibutton->view_dispatcher, IButtonViewLoading);
    ibutton_worker_read_set_callback(ibutton->worker, ibutton_read_callback, ibutton);
    ibutton_worker_read_start(ibutton->worker, ibutton->key);
}

static bool ibutton_scene_read_on_event(void* context, SceneManagerEvent event) {
    IButton* ibutton = context;
    if(event.type == SceneManagerEventTypeCustom && event.event == IButtonCustomEventReadDone) {
        notification_message(ibutton->notifications, &sequence_success);
        furi_string_reset(ibutton->status);
        scene_manager_next_scene(ibutton->scene_manager, IButtonSceneResult);
        return true;
    }
    return false;
}

static void ibutton_scene_read_on_exit(void* context) {
    IButton* ibutton = context;
    ibutton_worker_stop(ibutton->worker);
}

/* ---- scene: result ---- */

static void ibutton_scene_result_dialog_callback(DialogExResult result, void* context) {
    IButton* ibutton = context;
    const IButtonCustomEvent event = result == DialogExResultLeft  ? IButtonCustomEventEmulate :
                                     result == DialogExResultRight ? IButtonCustomEventWrite :
                                                                     IButtonCustomEventSave;
    view_dispatcher_send_custom_event(ibutton->view_dispatcher, event);
}

static void ibutton_scene_result_on_enter(void* context) {
    IButton* ibutton = context;
    const uint8_t* rom = ibutton_rom(ibutton);
    furi_string_printf(ibutton->text, "Family %02X\nSerial", rom[0]);
    for(int i = 6; i >= 1; i--) {
        furi_string_cat_printf(ibutton->text, " %02X", rom[i]);
    }
    furi_string_cat_printf(ibutton->text, "\nCRC %02X", rom[7]);
    if(!ibutton_protocols_is_valid(ibutton->protocols, ibutton->key)) {
        furi_string_cat_printf(ibutton->text, " (bad)");
    }
    if(furi_string_size(ibutton->status) > 0) {
        furi_string_cat_printf(ibutton->text, "\n%s", furi_string_get_cstr(ibutton->status));
    }

    const bool ds1990 = rom[0] == 0x01;
    dialog_ex_reset(ibutton->dialog_ex);
    dialog_ex_set_header(ibutton->dialog_ex, ds1990 ? "DS1990A" : "1-Wire key");
    dialog_ex_set_text(ibutton->dialog_ex, furi_string_get_cstr(ibutton->text));
    dialog_ex_set_left_button_text(ibutton->dialog_ex, "Emulate");
    dialog_ex_set_center_button_text(ibutton->dialog_ex, "Save");
    if(ibutton_protocols_is_writable(ibutton->protocols, ibutton->key)) {
        dialog_ex_set_right_button_text(ibutton->dialog_ex, "Write");
    }
    dialog_ex_set_result_callback(ibutton->dialog_ex, ibutton_scene_result_dialog_callback);
    dialog_ex_set_context(ibutton->dialog_ex, ibutton);
    view_dispatcher_switch_to_view(ibutton->view_dispatcher, IButtonViewDialogEx);
}

static void ibutton_save(IButton* ibutton) {
    const uint8_t* rom = ibutton_rom(ibutton);
    char name[24];
    snprintf(name, sizeof(name), "Key_%02X%02X%02X%02X%02X%02X", rom[6], rom[5], rom[4], rom[3], rom[2], rom[1]);
    char path[STORAGE_PATH_MAX];
    const bool ok = storage_build_path(path, sizeof(path), IBUTTON_FOLDER, name, IBUTTON_EXTENSION) &&
                    storage_ensure_folder(IBUTTON_FOLDER) && ibutton_protocols_save(ibutton->protocols, ibutton->key, path);
    furi_string_printf(ibutton->status, ok ? "Saved as %s" : "Could not save %s", name);
}

static bool ibutton_scene_result_on_event(void* context, SceneManagerEvent event) {
    IButton* ibutton = context;
    if(event.type == SceneManagerEventTypeBack) {
        scene_manager_search_and_switch_to_previous_scene(ibutton->scene_manager, IButtonSceneStart);
        return true;
    }
    if(event.type != SceneManagerEventTypeCustom) {
        return false;
    }
    switch(event.event) {
    case IButtonCustomEventSave:
        ibutton_save(ibutton);
        ibutton_scene_result_on_enter(ibutton);
        return true;
    case IButtonCustomEventWrite:
        if(ibutton_protocols_is_writable(ibutton->protocols, ibutton->key)) {
            scene_manager_next_scene(ibutton->scene_manager, IButtonSceneWrite);
        }
        return true;
    case IButtonCustomEventEmulate:
        scene_manager_next_scene(ibutton->scene_manager, IButtonSceneEmulate);
        return true;
    default:
        return false;
    }
}

static void ibutton_scene_result_on_exit(void* context) {
    IButton* ibutton = context;
    dialog_ex_reset(ibutton->dialog_ex);
}

/* ---- scene: write (to a blank; the worker retries until it takes) ---- */

static void ibutton_write_callback(void* context, iButtonWorkerWriteResult result) {
    IButton* ibutton = context;
    if(result == iButtonWorkerWriteOK) {
        view_dispatcher_send_custom_event(ibutton->view_dispatcher, IButtonCustomEventWriteOK);
    }
}

static void ibutton_scene_write_on_enter(void* context) {
    IButton* ibutton = context;
    loading_set_text(ibutton->loading, "Touch a blank (RW1990, RW2004, TM2004) to the contacts");
    view_dispatcher_switch_to_view(ibutton->view_dispatcher, IButtonViewLoading);
    ibutton_worker_write_set_callback(ibutton->worker, ibutton_write_callback, ibutton);
    ibutton_worker_write_id_start(ibutton->worker, ibutton->key);
}

static bool ibutton_scene_write_on_event(void* context, SceneManagerEvent event) {
    IButton* ibutton = context;
    if(event.type == SceneManagerEventTypeCustom && event.event == IButtonCustomEventWriteOK) {
        ibutton_worker_stop(ibutton->worker);
        notification_message(ibutton->notifications, &sequence_success);
        furi_string_set(ibutton->status, "Written to the blank");
        scene_manager_previous_scene(ibutton->scene_manager);
        return true;
    }
    return false;
}

static void ibutton_scene_write_on_exit(void* context) {
    IButton* ibutton = context;
    ibutton_worker_stop(ibutton->worker);
}

/* ---- scene: emulate (until Back) ---- */

static void ibutton_emulate_callback(void* context, bool emulated) {
    IButton* ibutton = context;
    if(emulated) {
        view_dispatcher_send_custom_event(ibutton->view_dispatcher, IButtonCustomEventEmulated);
    }
}

static void ibutton_scene_emulate_on_enter(void* context) {
    IButton* ibutton = context;
    loading_set_text(ibutton->loading, "Emulating. Touch the reader with the contacts");
    view_dispatcher_switch_to_view(ibutton->view_dispatcher, IButtonViewLoading);
    ibutton_worker_emulate_set_callback(ibutton->worker, ibutton_emulate_callback, ibutton);
    ibutton_worker_emulate_start(ibutton->worker, ibutton->key);
}

static bool ibutton_scene_emulate_on_event(void* context, SceneManagerEvent event) {
    IButton* ibutton = context;
    if(event.type == SceneManagerEventTypeCustom && event.event == IButtonCustomEventEmulated) {
        notification_message(ibutton->notifications, &sequence_success);
        return true;
    }
    return false;
}

static void ibutton_scene_emulate_on_exit(void* context) {
    IButton* ibutton = context;
    ibutton_worker_stop(ibutton->worker);
}

/* ---- scene table ---- */

static const AppSceneOnEnterCallback ibutton_on_enter_handlers[IButtonSceneNum] = {
    [IButtonSceneStart] = ibutton_scene_start_on_enter,
    [IButtonSceneRead] = ibutton_scene_read_on_enter,
    [IButtonSceneResult] = ibutton_scene_result_on_enter,
    [IButtonSceneWrite] = ibutton_scene_write_on_enter,
    [IButtonSceneEmulate] = ibutton_scene_emulate_on_enter,
};

static const AppSceneOnEventCallback ibutton_on_event_handlers[IButtonSceneNum] = {
    [IButtonSceneStart] = ibutton_scene_start_on_event,
    [IButtonSceneRead] = ibutton_scene_read_on_event,
    [IButtonSceneResult] = ibutton_scene_result_on_event,
    [IButtonSceneWrite] = ibutton_scene_write_on_event,
    [IButtonSceneEmulate] = ibutton_scene_emulate_on_event,
};

static const AppSceneOnExitCallback ibutton_on_exit_handlers[IButtonSceneNum] = {
    [IButtonSceneStart] = ibutton_scene_start_on_exit,
    [IButtonSceneRead] = ibutton_scene_read_on_exit,
    [IButtonSceneResult] = ibutton_scene_result_on_exit,
    [IButtonSceneWrite] = ibutton_scene_write_on_exit,
    [IButtonSceneEmulate] = ibutton_scene_emulate_on_exit,
};

static const SceneManagerHandlers ibutton_scene_handlers = {
    .on_enter_handlers = ibutton_on_enter_handlers,
    .on_event_handlers = ibutton_on_event_handlers,
    .on_exit_handlers = ibutton_on_exit_handlers,
    .scene_num = IButtonSceneNum,
};

/* ---- application ---- */

static bool ibutton_custom_event_callback(void* context, uint32_t event) {
    IButton* ibutton = context;
    return scene_manager_handle_custom_event(ibutton->scene_manager, event);
}

static bool ibutton_back_event_callback(void* context) {
    IButton* ibutton = context;
    return scene_manager_handle_back_event(ibutton->scene_manager);
}

static void ibutton_tick_event_callback(void* context) {
    IButton* ibutton = context;
    scene_manager_handle_tick_event(ibutton->scene_manager);
}

int32_t ibutton_app(void* p) {
    UNUSED(p);
    IButton* ibutton = calloc(1, sizeof(IButton));
    furi_check(ibutton);
    ibutton->text = furi_string_alloc();
    ibutton->status = furi_string_alloc();
    ibutton->gui = furi_record_open(RECORD_GUI);
    ibutton->notifications = furi_record_open(RECORD_NOTIFICATION);

    ibutton->protocols = ibutton_protocols_alloc();
    ibutton->key = ibutton_key_alloc(ibutton_protocols_get_max_data_size(ibutton->protocols));
    ibutton->worker = ibutton_worker_alloc(ibutton->protocols);
    ibutton_worker_start_thread(ibutton->worker);

    ibutton->view_dispatcher = view_dispatcher_alloc();
    ibutton->scene_manager = scene_manager_alloc(&ibutton_scene_handlers, ibutton);
    view_dispatcher_set_event_callback_context(ibutton->view_dispatcher, ibutton);
    view_dispatcher_set_custom_event_callback(ibutton->view_dispatcher, ibutton_custom_event_callback);
    view_dispatcher_set_navigation_event_callback(ibutton->view_dispatcher, ibutton_back_event_callback);
    view_dispatcher_set_tick_event_callback(ibutton->view_dispatcher, ibutton_tick_event_callback, 250);

    ibutton->submenu = submenu_alloc();
    view_dispatcher_add_view(ibutton->view_dispatcher, IButtonViewSubmenu, submenu_get_view(ibutton->submenu));
    ibutton->loading = loading_alloc();
    view_dispatcher_add_view(ibutton->view_dispatcher, IButtonViewLoading, loading_get_view(ibutton->loading));
    ibutton->dialog_ex = dialog_ex_alloc();
    view_dispatcher_add_view(ibutton->view_dispatcher, IButtonViewDialogEx, dialog_ex_get_view(ibutton->dialog_ex));
    view_dispatcher_attach_to_gui(ibutton->view_dispatcher, ibutton->gui, ViewDispatcherTypeFullscreen);

    scene_manager_next_scene(ibutton->scene_manager, IButtonSceneStart);
    view_dispatcher_run(ibutton->view_dispatcher);

    scene_manager_stop(ibutton->scene_manager);
    ibutton_worker_stop(ibutton->worker);
    ibutton_worker_stop_thread(ibutton->worker);
    ibutton_worker_free(ibutton->worker);
    ibutton_key_free(ibutton->key);
    ibutton_protocols_free(ibutton->protocols);
    view_dispatcher_remove_view(ibutton->view_dispatcher, IButtonViewSubmenu);
    submenu_free(ibutton->submenu);
    view_dispatcher_remove_view(ibutton->view_dispatcher, IButtonViewLoading);
    loading_free(ibutton->loading);
    view_dispatcher_remove_view(ibutton->view_dispatcher, IButtonViewDialogEx);
    dialog_ex_free(ibutton->dialog_ex);
    scene_manager_free(ibutton->scene_manager);
    view_dispatcher_free(ibutton->view_dispatcher);
    furi_record_close(RECORD_NOTIFICATION);
    furi_record_close(RECORD_GUI);
    furi_string_free(ibutton->status);
    furi_string_free(ibutton->text);
    free(ibutton);
    return 0;
}
