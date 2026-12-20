#include <furi.h>
#include <furi_hal.h>
#include <gui/gui.h>
#include <gui/modules/dialog_ex.h>
#include <gui/modules/loading.h>
#include <gui/modules/submenu.h>
#include <gui/scene_manager.h>
#include <gui/view_dispatcher.h>
#include <notification/notification.h>

/* iButton: reads the ROM of a 1-Wire key. Small enough that the scenes live
 * in this one file; larger apps split them out (see main/subghz). */

typedef enum {
    IButtonViewSubmenu,
    IButtonViewLoading,
    IButtonViewDialogEx,
} IButtonView;

typedef enum {
    IButtonSceneStart,
    IButtonSceneRead,
    IButtonSceneResult,
    IButtonSceneNum,
} IButtonScene;

typedef enum {
    IButtonCustomEventRead,
    IButtonCustomEventDone,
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
    uint8_t rom[8];
} IButton;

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

/* ---- scene: read (polls the contacts on every tick) ---- */

static void ibutton_scene_read_on_enter(void* context) {
    IButton* ibutton = context;
    loading_set_text(ibutton->loading, "Touch a key to the contacts");
    view_dispatcher_switch_to_view(ibutton->view_dispatcher, IButtonViewLoading);
}

static bool ibutton_scene_read_on_event(void* context, SceneManagerEvent event) {
    IButton* ibutton = context;
    if(event.type == SceneManagerEventTypeTick && furi_hal_ibutton_read_rom(ibutton->rom)) {
        notification_message(ibutton->notifications, &sequence_success);
        scene_manager_next_scene(ibutton->scene_manager, IButtonSceneResult);
        return true;
    }
    return false;
}

static void ibutton_scene_read_on_exit(void* context) {
    UNUSED(context);
}

/* ---- scene: result ---- */

static void ibutton_scene_result_dialog_callback(DialogExResult result, void* context) {
    IButton* ibutton = context;
    UNUSED(result);
    view_dispatcher_send_custom_event(ibutton->view_dispatcher, IButtonCustomEventDone);
}

static void ibutton_scene_result_on_enter(void* context) {
    IButton* ibutton = context;
    furi_string_printf(ibutton->text, "Family %02X\nSerial", ibutton->rom[0]);
    for(int i = 6; i >= 1; i--) {
        furi_string_cat_printf(ibutton->text, " %02X", ibutton->rom[i]);
    }
    furi_string_cat_printf(ibutton->text, "\nCRC %02X", ibutton->rom[7]);

    dialog_ex_reset(ibutton->dialog_ex);
    dialog_ex_set_header(ibutton->dialog_ex, ibutton->rom[0] == 0x01 ? "DS1990A" : "1-Wire key");
    dialog_ex_set_text(ibutton->dialog_ex, furi_string_get_cstr(ibutton->text));
    dialog_ex_set_center_button_text(ibutton->dialog_ex, "Done");
    dialog_ex_set_result_callback(ibutton->dialog_ex, ibutton_scene_result_dialog_callback);
    dialog_ex_set_context(ibutton->dialog_ex, ibutton);
    view_dispatcher_switch_to_view(ibutton->view_dispatcher, IButtonViewDialogEx);
}

static bool ibutton_scene_result_on_event(void* context, SceneManagerEvent event) {
    IButton* ibutton = context;
    const bool done = event.type == SceneManagerEventTypeCustom && event.event == IButtonCustomEventDone;
    if(done || event.type == SceneManagerEventTypeBack) {
        scene_manager_search_and_switch_to_previous_scene(ibutton->scene_manager, IButtonSceneStart);
        return true;
    }
    return false;
}

static void ibutton_scene_result_on_exit(void* context) {
    IButton* ibutton = context;
    dialog_ex_reset(ibutton->dialog_ex);
}

/* ---- scene table ---- */

static const AppSceneOnEnterCallback ibutton_on_enter_handlers[IButtonSceneNum] = {
    [IButtonSceneStart] = ibutton_scene_start_on_enter,
    [IButtonSceneRead] = ibutton_scene_read_on_enter,
    [IButtonSceneResult] = ibutton_scene_result_on_enter,
};

static const AppSceneOnEventCallback ibutton_on_event_handlers[IButtonSceneNum] = {
    [IButtonSceneStart] = ibutton_scene_start_on_event,
    [IButtonSceneRead] = ibutton_scene_read_on_event,
    [IButtonSceneResult] = ibutton_scene_result_on_event,
};

static const AppSceneOnExitCallback ibutton_on_exit_handlers[IButtonSceneNum] = {
    [IButtonSceneStart] = ibutton_scene_start_on_exit,
    [IButtonSceneRead] = ibutton_scene_read_on_exit,
    [IButtonSceneResult] = ibutton_scene_result_on_exit,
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
    ibutton->gui = furi_record_open(RECORD_GUI);
    ibutton->notifications = furi_record_open(RECORD_NOTIFICATION);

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
    furi_string_free(ibutton->text);
    free(ibutton);
    return 0;
}
