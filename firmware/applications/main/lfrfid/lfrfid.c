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
#include <lfrfid/em4100.h>
#include <lfrfid/lfrfid_worker.h>
#include <notification/notification.h>
#include <storage/storage.h>

/* 125 kHz RFID: read EM4100 tags (the common read-only fobs and cards),
 * keep them on the card as /ext/lfrfid/<name>.rfid, the format Flipper uses,
 * and write a saved tag to a T5577 blank (Flipper's LFRFIDWorker). The
 * board's front end is a reader, so tags are not emulated. */

#define LFRFID_FOLDER "lfrfid"
#define LFRFID_EXTENSION ".rfid"
#define LFRFID_SAVED_MAX 32
#define LFRFID_TICK_MS 50

typedef enum {
    LfRfidViewSubmenu,
    LfRfidViewDialogEx,
    LfRfidViewTextInput,
    LfRfidViewPopup,
    LfRfidViewLoading,
} LfRfidView;

#define LFRFID_SCENES(X)     \
    X(start, Start)          \
    X(read, Read)            \
    X(key_info, KeyInfo)     \
    X(save_name, SaveName)   \
    X(saved, Saved)          \
    X(delete, Delete)        \
    X(write, Write)          \
    X(done, Done)

typedef enum {
#define X(name, id) LfRfidScene##id,
    LFRFID_SCENES(X)
#undef X
    LfRfidSceneNum,
} LfRfidScene;

typedef enum {
    /* Low values are submenu indexes. */
    LfRfidCustomEventDialogLeft = 100,
    LfRfidCustomEventDialogCenter,
    LfRfidCustomEventDialogRight,
    LfRfidCustomEventTextDone,
    LfRfidCustomEventPopupDone,
    LfRfidCustomEventWrite = 110, /* + LFRFIDWorkerWriteResult */
} LfRfidCustomEvent;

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

    Em4100Decoder decoder;
    uint8_t data[EM4100_DATA_SIZE];
    bool from_file;
    char name[STORAGE_NAME_MAX + 1];
    char (*saved)[STORAGE_NAME_MAX + 1];
    size_t saved_count;

    bool done_ok;
    uint32_t done_return_scene;

    ProtocolDict* dict;
    LFRFIDWorker* worker;
} LfRfid;

static void lfrfid_dialog_callback(DialogExResult result, void* context) {
    LfRfid* app = context;
    view_dispatcher_send_custom_event(app->view_dispatcher, LfRfidCustomEventDialogLeft + (uint32_t)result);
}

static void lfrfid_submenu_callback(void* context, uint32_t index) {
    LfRfid* app = context;
    view_dispatcher_send_custom_event(app->view_dispatcher, index);
}

static void lfrfid_show_done(LfRfid* app, bool ok, const char* message, uint32_t return_scene) {
    app->done_ok = ok;
    app->done_return_scene = return_scene;
    furi_string_set(app->text, message);
    scene_manager_next_scene(app->scene_manager, LfRfidSceneDone);
}

/* ---- scene: start ---- */

enum {
    StartIndexRead,
    StartIndexSaved,
};

static void lfrfid_scene_start_on_enter(void* context) {
    LfRfid* app = context;
    submenu_reset(app->submenu);
    submenu_set_header(app->submenu, "125 kHz RFID");
    submenu_add_item(app->submenu, "Read", StartIndexRead, lfrfid_submenu_callback, app);
    submenu_add_item(app->submenu, "Saved", StartIndexSaved, lfrfid_submenu_callback, app);
    view_dispatcher_switch_to_view(app->view_dispatcher, LfRfidViewSubmenu);
}

static bool lfrfid_scene_start_on_event(void* context, SceneManagerEvent event) {
    LfRfid* app = context;
    if(event.type != SceneManagerEventTypeCustom) {
        return false;
    }
    if(event.event == StartIndexRead) {
        scene_manager_next_scene(app->scene_manager, LfRfidSceneRead);
        return true;
    }
    if(event.event == StartIndexSaved) {
        scene_manager_next_scene(app->scene_manager, LfRfidSceneSaved);
        return true;
    }
    return false;
}

static void lfrfid_scene_start_on_exit(void* context) {
    LfRfid* app = context;
    submenu_reset(app->submenu);
}

/* ---- scene: read (field on, decode what the tag sends back) ---- */

static void lfrfid_scene_read_on_enter(void* context) {
    LfRfid* app = context;
    em4100_decoder_reset(&app->decoder);
    const bool ok = furi_hal_rfid_read_start();
    loading_set_text(app->loading, ok ? "Hold a tag against the back of Fox One" : "The reader did not start");
    view_dispatcher_switch_to_view(app->view_dispatcher, LfRfidViewLoading);
}

static bool lfrfid_scene_read_on_event(void* context, SceneManagerEvent event) {
    LfRfid* app = context;
    if(event.type != SceneManagerEventTypeTick) {
        return false;
    }
    int32_t batch[128];
    /* A tag sends about 4000 edges a second: a handful of batches per tick keeps up. */
    for(int round = 0; round < 8; round++) {
        const size_t count = furi_hal_rfid_read(batch, COUNT_OF(batch), 0);
        if(count == 0) {
            break;
        }
        for(size_t i = 0; i < count; i++) {
            const bool level = batch[i] > 0;
            if(em4100_decoder_feed(&app->decoder, level, (uint32_t)(level ? batch[i] : -batch[i]), app->data)) {
                app->from_file = false;
                notification_message(app->notifications, &sequence_success);
                scene_manager_next_scene(app->scene_manager, LfRfidSceneKeyInfo);
                return true;
            }
        }
    }
    return true;
}

static void lfrfid_scene_read_on_exit(void* context) {
    UNUSED(context);
    furi_hal_rfid_read_stop(); /* field off: it is the board's biggest load */
}

/* ---- scene: key info ---- */

static void lfrfid_scene_key_info_on_enter(void* context) {
    LfRfid* app = context;
    const uint8_t* d = app->data;
    /* Cards usually carry the low four bytes printed as a ten-digit number. */
    const uint32_t number = ((uint32_t)d[1] << 24) | ((uint32_t)d[2] << 16) | ((uint32_t)d[3] << 8) | d[4];
    dialog_ex_reset(app->dialog_ex);
    dialog_ex_set_header(app->dialog_ex, "EM4100");
    furi_string_printf(
        app->text, "ID %02X %02X %02X %02X %02X\nCard %010lu", d[0], d[1], d[2], d[3], d[4], (unsigned long)number);
    if(app->from_file) {
        furi_string_cat_printf(app->text, "\nFile %s", app->name);
        dialog_ex_set_left_button_text(app->dialog_ex, "Delete");
        dialog_ex_set_right_button_text(app->dialog_ex, "Write");
    } else {
        dialog_ex_set_center_button_text(app->dialog_ex, "Save");
    }
    dialog_ex_set_text(app->dialog_ex, furi_string_get_cstr(app->text));
    dialog_ex_set_result_callback(app->dialog_ex, lfrfid_dialog_callback);
    dialog_ex_set_context(app->dialog_ex, app);
    view_dispatcher_switch_to_view(app->view_dispatcher, LfRfidViewDialogEx);
}

static bool lfrfid_scene_key_info_on_event(void* context, SceneManagerEvent event) {
    LfRfid* app = context;
    if(event.type == SceneManagerEventTypeBack && !app->from_file) {
        /* Back from a fresh read goes to the menu, not into another read. */
        scene_manager_search_and_switch_to_previous_scene(app->scene_manager, LfRfidSceneStart);
        return true;
    }
    if(event.type != SceneManagerEventTypeCustom) {
        return false;
    }
    if(event.event == LfRfidCustomEventDialogCenter && !app->from_file) {
        scene_manager_next_scene(app->scene_manager, LfRfidSceneSaveName);
        return true;
    }
    if(event.event == LfRfidCustomEventDialogLeft && app->from_file) {
        scene_manager_next_scene(app->scene_manager, LfRfidSceneDelete);
        return true;
    }
    if(event.event == LfRfidCustomEventDialogRight && app->from_file) {
        scene_manager_next_scene(app->scene_manager, LfRfidSceneWrite);
        return true;
    }
    return false;
}

static void lfrfid_scene_key_info_on_exit(void* context) {
    LfRfid* app = context;
    dialog_ex_reset(app->dialog_ex);
}

/* ---- scene: save name ---- */

static void lfrfid_scene_save_name_callback(void* context) {
    LfRfid* app = context;
    view_dispatcher_send_custom_event(app->view_dispatcher, LfRfidCustomEventTextDone);
}

static void lfrfid_scene_save_name_on_enter(void* context) {
    LfRfid* app = context;
    snprintf(app->name, sizeof(app->name), "Tag_%02X%02X%02X%02X%02X", app->data[0], app->data[1], app->data[2], app->data[3], app->data[4]);
    text_input_reset(app->text_input);
    text_input_set_header_text(app->text_input, "Name the tag");
    text_input_set_result_callback(app->text_input, lfrfid_scene_save_name_callback, app, app->name, sizeof(app->name), false);
    view_dispatcher_switch_to_view(app->view_dispatcher, LfRfidViewTextInput);
}

static bool lfrfid_scene_save_name_on_event(void* context, SceneManagerEvent event) {
    LfRfid* app = context;
    if(event.type != SceneManagerEventTypeCustom || event.event != LfRfidCustomEventTextDone) {
        return false;
    }
    char path[STORAGE_PATH_MAX];
    if(!storage_build_path(path, sizeof(path), LFRFID_FOLDER, app->name, LFRFID_EXTENSION)) {
        lfrfid_show_done(app, false, "That name cannot be used", LfRfidSceneKeyInfo);
    } else if(storage_file_exists(path)) {
        lfrfid_show_done(app, false, "A tag with that name exists", LfRfidSceneKeyInfo);
    } else if(storage_ensure_folder(LFRFID_FOLDER) && em4100_save(app->data, path)) {
        lfrfid_show_done(app, true, "Saved", LfRfidSceneStart);
    } else {
        lfrfid_show_done(app, false, "Could not write to the SD card", LfRfidSceneKeyInfo);
    }
    return true;
}

static void lfrfid_scene_save_name_on_exit(void* context) {
    LfRfid* app = context;
    text_input_reset(app->text_input);
}

/* ---- scene: saved ---- */

static void lfrfid_scene_saved_on_enter(void* context) {
    LfRfid* app = context;
    app->saved_count = storage_list_files(LFRFID_FOLDER, LFRFID_EXTENSION, app->saved, LFRFID_SAVED_MAX);
    if(app->saved_count == 0) {
        dialog_ex_reset(app->dialog_ex);
        dialog_ex_set_header(app->dialog_ex, "Saved");
        dialog_ex_set_text(app->dialog_ex, "No tags saved yet. Read one and save it, or copy .rfid files to /lfrfid on the SD card.");
        dialog_ex_set_center_button_text(app->dialog_ex, "OK");
        dialog_ex_set_result_callback(app->dialog_ex, lfrfid_dialog_callback);
        dialog_ex_set_context(app->dialog_ex, app);
        view_dispatcher_switch_to_view(app->view_dispatcher, LfRfidViewDialogEx);
        return;
    }
    submenu_reset(app->submenu);
    submenu_set_header(app->submenu, "Saved");
    for(size_t i = 0; i < app->saved_count; i++) {
        submenu_add_item(app->submenu, app->saved[i], (uint32_t)i, lfrfid_submenu_callback, app);
    }
    view_dispatcher_switch_to_view(app->view_dispatcher, LfRfidViewSubmenu);
}

static bool lfrfid_scene_saved_on_event(void* context, SceneManagerEvent event) {
    LfRfid* app = context;
    if(event.type != SceneManagerEventTypeCustom) {
        return false;
    }
    if(event.event == LfRfidCustomEventDialogCenter) {
        scene_manager_previous_scene(app->scene_manager);
        return true;
    }
    if(event.event >= app->saved_count) {
        return false;
    }
    char path[STORAGE_PATH_MAX];
    strlcpy(app->name, app->saved[event.event], sizeof(app->name));
    if(storage_build_path(path, sizeof(path), LFRFID_FOLDER, app->name, LFRFID_EXTENSION) && em4100_load(app->data, path)) {
        app->from_file = true;
        scene_manager_next_scene(app->scene_manager, LfRfidSceneKeyInfo);
    } else {
        lfrfid_show_done(app, false, "This kind of tag is not supported yet", LfRfidSceneSaved);
    }
    return true;
}

static void lfrfid_scene_saved_on_exit(void* context) {
    LfRfid* app = context;
    submenu_reset(app->submenu);
    dialog_ex_reset(app->dialog_ex);
}

/* ---- scene: delete ---- */

static void lfrfid_scene_delete_on_enter(void* context) {
    LfRfid* app = context;
    dialog_ex_reset(app->dialog_ex);
    dialog_ex_set_header(app->dialog_ex, "Delete tag?");
    dialog_ex_set_text(app->dialog_ex, app->name);
    dialog_ex_set_left_button_text(app->dialog_ex, "Cancel");
    dialog_ex_set_right_button_text(app->dialog_ex, "Delete");
    dialog_ex_set_result_callback(app->dialog_ex, lfrfid_dialog_callback);
    dialog_ex_set_context(app->dialog_ex, app);
    view_dispatcher_switch_to_view(app->view_dispatcher, LfRfidViewDialogEx);
}

static bool lfrfid_scene_delete_on_event(void* context, SceneManagerEvent event) {
    LfRfid* app = context;
    if(event.type != SceneManagerEventTypeCustom) {
        return false;
    }
    if(event.event == LfRfidCustomEventDialogLeft) {
        scene_manager_previous_scene(app->scene_manager);
        return true;
    }
    if(event.event == LfRfidCustomEventDialogRight) {
        char path[STORAGE_PATH_MAX];
        const bool ok = storage_build_path(path, sizeof(path), LFRFID_FOLDER, app->name, LFRFID_EXTENSION) &&
                        storage_remove(path);
        lfrfid_show_done(app, ok, ok ? "Deleted" : "Could not delete", LfRfidSceneSaved);
        return true;
    }
    return false;
}

static void lfrfid_scene_delete_on_exit(void* context) {
    LfRfid* app = context;
    dialog_ex_reset(app->dialog_ex);
}

/* ---- scene: write (to a T5577, then read back) ---- */

static void lfrfid_write_callback(LFRFIDWorkerWriteResult result, void* context) {
    LfRfid* app = context;
    view_dispatcher_send_custom_event(app->view_dispatcher, LfRfidCustomEventWrite + (uint32_t)result);
}

static void lfrfid_scene_write_on_enter(void* context) {
    LfRfid* app = context;
    app->dict = protocol_dict_alloc(lfrfid_protocols, LFRFIDProtocolMax);
    protocol_dict_set_data(app->dict, LFRFIDProtocolEM4100, app->data, EM4100_DATA_SIZE);
    app->worker = lfrfid_worker_alloc(app->dict);
    lfrfid_worker_start_thread(app->worker);
    lfrfid_worker_write_start(app->worker, LFRFIDProtocolEM4100, lfrfid_write_callback, app);
    loading_set_text(app->loading, "Hold a T5577 tag against the back of Fox One");
    view_dispatcher_switch_to_view(app->view_dispatcher, LfRfidViewLoading);
}

static bool lfrfid_scene_write_on_event(void* context, SceneManagerEvent event) {
    LfRfid* app = context;
    if(event.type != SceneManagerEventTypeCustom || event.event < LfRfidCustomEventWrite) {
        return false;
    }
    switch(event.event - LfRfidCustomEventWrite) {
    case LFRFIDWorkerWriteOK:
        notification_message(app->notifications, &sequence_success);
        lfrfid_show_done(app, true, "Written", LfRfidSceneKeyInfo);
        break;
    case LFRFIDWorkerWriteProtocolCannotBeWritten:
        lfrfid_show_done(app, false, "This kind of tag cannot be written", LfRfidSceneKeyInfo);
        break;
    case LFRFIDWorkerWriteFobCannotBeWritten:
        lfrfid_show_done(app, false, "The tag did not take the data. Is it a T5577?", LfRfidSceneKeyInfo);
        break;
    case LFRFIDWorkerWriteTooLongToWrite:
        loading_set_text(app->loading, "Still trying. Move the tag a little, or try another T5577");
        break;
    default:
        break;
    }
    return true;
}

static void lfrfid_scene_write_on_exit(void* context) {
    LfRfid* app = context;
    lfrfid_worker_stop(app->worker);
    lfrfid_worker_stop_thread(app->worker);
    lfrfid_worker_free(app->worker);
    protocol_dict_free(app->dict);
    app->worker = NULL;
    app->dict = NULL;
}

/* ---- scene: done ---- */

static void lfrfid_scene_done_popup_callback(void* context) {
    LfRfid* app = context;
    view_dispatcher_send_custom_event(app->view_dispatcher, LfRfidCustomEventPopupDone);
}

static void lfrfid_scene_done_on_enter(void* context) {
    LfRfid* app = context;
    popup_reset(app->popup);
    popup_set_header(app->popup, app->done_ok ? "Done" : "Problem");
    popup_set_text(app->popup, furi_string_get_cstr(app->text));
    popup_set_icon(app->popup, app->done_ok ? PopupIconOk : PopupIconError);
    popup_set_timeout(app->popup, app->done_ok ? 1200 : 3000);
    popup_enable_timeout(app->popup);
    popup_set_callback(app->popup, lfrfid_scene_done_popup_callback);
    popup_set_context(app->popup, app);
    view_dispatcher_switch_to_view(app->view_dispatcher, LfRfidViewPopup);
}

static bool lfrfid_scene_done_on_event(void* context, SceneManagerEvent event) {
    LfRfid* app = context;
    const bool leave = event.type == SceneManagerEventTypeBack ||
                       (event.type == SceneManagerEventTypeCustom && event.event == LfRfidCustomEventPopupDone);
    if(leave && !scene_manager_search_and_switch_to_previous_scene(app->scene_manager, app->done_return_scene)) {
        scene_manager_previous_scene(app->scene_manager);
    }
    return leave;
}

static void lfrfid_scene_done_on_exit(void* context) {
    LfRfid* app = context;
    popup_reset(app->popup);
}

/* ---- scene table ---- */

static const AppSceneOnEnterCallback lfrfid_on_enter_handlers[LfRfidSceneNum] = {
#define X(name, id) [LfRfidScene##id] = lfrfid_scene_##name##_on_enter,
    LFRFID_SCENES(X)
#undef X
};

static const AppSceneOnEventCallback lfrfid_on_event_handlers[LfRfidSceneNum] = {
#define X(name, id) [LfRfidScene##id] = lfrfid_scene_##name##_on_event,
    LFRFID_SCENES(X)
#undef X
};

static const AppSceneOnExitCallback lfrfid_on_exit_handlers[LfRfidSceneNum] = {
#define X(name, id) [LfRfidScene##id] = lfrfid_scene_##name##_on_exit,
    LFRFID_SCENES(X)
#undef X
};

static const SceneManagerHandlers lfrfid_scene_handlers = {
    .on_enter_handlers = lfrfid_on_enter_handlers,
    .on_event_handlers = lfrfid_on_event_handlers,
    .on_exit_handlers = lfrfid_on_exit_handlers,
    .scene_num = LfRfidSceneNum,
};

/* ---- application ---- */

static bool lfrfid_custom_event_callback(void* context, uint32_t event) {
    LfRfid* app = context;
    return scene_manager_handle_custom_event(app->scene_manager, event);
}

static bool lfrfid_back_event_callback(void* context) {
    LfRfid* app = context;
    return scene_manager_handle_back_event(app->scene_manager);
}

static void lfrfid_tick_event_callback(void* context) {
    LfRfid* app = context;
    scene_manager_handle_tick_event(app->scene_manager);
}

int32_t lfrfid_app(void* p) {
    UNUSED(p);
    LfRfid* app = calloc(1, sizeof(LfRfid));
    furi_check(app);
    app->saved = calloc(LFRFID_SAVED_MAX, sizeof(app->saved[0]));
    furi_check(app->saved);
    app->text = furi_string_alloc();
    app->gui = furi_record_open(RECORD_GUI);
    app->notifications = furi_record_open(RECORD_NOTIFICATION);

    app->view_dispatcher = view_dispatcher_alloc();
    app->scene_manager = scene_manager_alloc(&lfrfid_scene_handlers, app);
    view_dispatcher_set_event_callback_context(app->view_dispatcher, app);
    view_dispatcher_set_custom_event_callback(app->view_dispatcher, lfrfid_custom_event_callback);
    view_dispatcher_set_navigation_event_callback(app->view_dispatcher, lfrfid_back_event_callback);
    view_dispatcher_set_tick_event_callback(app->view_dispatcher, lfrfid_tick_event_callback, LFRFID_TICK_MS);

    app->submenu = submenu_alloc();
    app->dialog_ex = dialog_ex_alloc();
    app->text_input = text_input_alloc();
    app->popup = popup_alloc();
    app->loading = loading_alloc();
    view_dispatcher_add_view(app->view_dispatcher, LfRfidViewSubmenu, submenu_get_view(app->submenu));
    view_dispatcher_add_view(app->view_dispatcher, LfRfidViewDialogEx, dialog_ex_get_view(app->dialog_ex));
    view_dispatcher_add_view(app->view_dispatcher, LfRfidViewTextInput, text_input_get_view(app->text_input));
    view_dispatcher_add_view(app->view_dispatcher, LfRfidViewPopup, popup_get_view(app->popup));
    view_dispatcher_add_view(app->view_dispatcher, LfRfidViewLoading, loading_get_view(app->loading));
    view_dispatcher_attach_to_gui(app->view_dispatcher, app->gui, ViewDispatcherTypeFullscreen);

    scene_manager_next_scene(app->scene_manager, LfRfidSceneStart);
    view_dispatcher_run(app->view_dispatcher);

    scene_manager_stop(app->scene_manager);
    furi_hal_rfid_read_stop();
    for(uint32_t view = LfRfidViewSubmenu; view <= LfRfidViewLoading; view++) {
        view_dispatcher_remove_view(app->view_dispatcher, view);
    }
    submenu_free(app->submenu);
    dialog_ex_free(app->dialog_ex);
    text_input_free(app->text_input);
    popup_free(app->popup);
    loading_free(app->loading);
    scene_manager_free(app->scene_manager);
    view_dispatcher_free(app->view_dispatcher);
    furi_record_close(RECORD_NOTIFICATION);
    furi_record_close(RECORD_GUI);
    furi_string_free(app->text);
    free(app->saved);
    free(app);
    return 0;
}
