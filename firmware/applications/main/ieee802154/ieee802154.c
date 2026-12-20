#include <stdio.h>
#include <string.h>

#include <furi.h>
#include <furi_hal.h>
#include <gui/gui.h>
#include <gui/modules/dialog_ex.h>
#include <gui/modules/loading.h>
#include <gui/modules/submenu.h>
#include <gui/modules/text_box.h>
#include <gui/scene_manager.h>
#include <gui/view_dispatcher.h>

/* Zigbee / Thread: both run on IEEE 802.15.4 at 2.4 GHz, which the board's
 * second processor (an ESP32-H2 running firmware/h2) speaks. This app asks it
 * to find the networks in range and to measure how busy each channel is, and
 * opens the bridge through which that processor gets its firmware. */

#define SCAN_TIMEOUT_MS 6000
#define ENERGY_TIMEOUT_MS 4000

typedef enum {
    Ieee802154ViewSubmenu,
    Ieee802154ViewLoading,
    Ieee802154ViewTextBox,
    Ieee802154ViewDialogEx,
} Ieee802154View;

#define IEEE802154_SCENES(X) \
    X(start, Start)          \
    X(work, Work)            \
    X(result, Result)        \
    X(radio, Radio)          \
    X(bridge, Bridge)

typedef enum {
#define X(name, id) Ieee802154Scene##id,
    IEEE802154_SCENES(X)
#undef X
    Ieee802154SceneNum,
} Ieee802154Scene;

typedef enum {
    Ieee802154JobScan,
    Ieee802154JobEnergy,
    Ieee802154JobRadio,
} Ieee802154Job;

typedef enum {
    Ieee802154CustomEventDialogLeft = 100,
    Ieee802154CustomEventDialogCenter,
    Ieee802154CustomEventDialogRight,
} Ieee802154CustomEvent;

typedef struct {
    Gui* gui;
    ViewDispatcher* view_dispatcher;
    SceneManager* scene_manager;
    Submenu* submenu;
    Loading* loading;
    TextBox* text_box;
    DialogEx* dialog_ex;
    FuriString* text;
    Ieee802154Job job;
    bool job_started;
    bool radio_ok;
    unsigned found;
} Ieee802154;

static void ieee802154_submenu_callback(void* context, uint32_t index) {
    Ieee802154* app = context;
    view_dispatcher_send_custom_event(app->view_dispatcher, index);
}

static void ieee802154_dialog_callback(DialogExResult result, void* context) {
    Ieee802154* app = context;
    view_dispatcher_send_custom_event(app->view_dispatcher, Ieee802154CustomEventDialogLeft + (uint32_t)result);
}

/* Finds "key=" in a reply line and copies its value (up to the next space). */
static bool reply_field(const char* line, const char* key, char* value, size_t size) {
    const size_t key_length = strlen(key);
    const char* cursor = line;
    while((cursor = strstr(cursor, key)) != NULL) {
        if((cursor == line || cursor[-1] == ' ') && cursor[key_length] == '=') {
            cursor += key_length + 1;
            size_t length = strcspn(cursor, " ");
            if(length >= size) {
                length = size - 1;
            }
            memcpy(value, cursor, length);
            value[length] = '\0';
            return true;
        }
        cursor += key_length;
    }
    return false;
}

/* "beacon ch=15 pan=1A62 addr=0000 rssi=-52 lqi=180 permit=0 proto=zigbee" */
static void ieee802154_scan_line(const char* line, void* context) {
    Ieee802154* app = context;
    char channel[4], pan[6], address[18], rssi[6], permit[3], protocol[10];
    if(strncmp(line, "beacon ", 7) != 0 || !reply_field(line, "ch", channel, sizeof(channel)) ||
       !reply_field(line, "pan", pan, sizeof(pan)) || !reply_field(line, "addr", address, sizeof(address)) ||
       !reply_field(line, "rssi", rssi, sizeof(rssi)) || !reply_field(line, "permit", permit, sizeof(permit)) ||
       !reply_field(line, "proto", protocol, sizeof(protocol))) {
        return;
    }
    const char* kind = strcmp(protocol, "zigbee") == 0 ? "Zigbee" : (strcmp(protocol, "thread") == 0 ? "Thread" : "802.15.4");
    furi_string_cat_printf(
        app->text,
        "%s  PAN %s  channel %s\n%s dBm  from %s%s\n\n",
        kind,
        pan,
        channel,
        rssi,
        address,
        strcmp(permit, "1") == 0 ? "  open to join" : "");
    app->found++;
}

/* "energy ch=11 dbm=-93" becomes a row with a bar: ten steps from -100 to -50 dBm. */
static void ieee802154_energy_line(const char* line, void* context) {
    Ieee802154* app = context;
    char channel[4], dbm[6];
    if(strncmp(line, "energy ", 7) != 0 || !reply_field(line, "ch", channel, sizeof(channel)) ||
       !reply_field(line, "dbm", dbm, sizeof(dbm))) {
        return;
    }
    int level = (atoi(dbm) + 100) / 5;
    level = level < 0 ? 0 : (level > 10 ? 10 : level);
    furi_string_cat_printf(app->text, "%s  %4s dBm  ", channel, dbm);
    for(int i = 0; i < level; i++) {
        furi_string_cat(app->text, "#");
    }
    furi_string_cat(app->text, "\n");
    app->found++;
}

/* ---- scene: start ---- */

static void ieee802154_scene_start_on_enter(void* context) {
    Ieee802154* app = context;
    submenu_reset(app->submenu);
    submenu_set_header(app->submenu, "Zigbee / Thread");
    submenu_add_item(app->submenu, "Scan networks", Ieee802154JobScan, ieee802154_submenu_callback, app);
    submenu_add_item(app->submenu, "Channel energy", Ieee802154JobEnergy, ieee802154_submenu_callback, app);
    submenu_add_item(app->submenu, "Radio firmware", Ieee802154JobRadio, ieee802154_submenu_callback, app);
    view_dispatcher_switch_to_view(app->view_dispatcher, Ieee802154ViewSubmenu);
}

static bool ieee802154_scene_start_on_event(void* context, SceneManagerEvent event) {
    Ieee802154* app = context;
    if(event.type != SceneManagerEventTypeCustom || event.event > Ieee802154JobRadio) {
        return false;
    }
    app->job = (Ieee802154Job)event.event;
    scene_manager_next_scene(app->scene_manager, Ieee802154SceneWork);
    return true;
}

static void ieee802154_scene_start_on_exit(void* context) {
    Ieee802154* app = context;
    submenu_reset(app->submenu);
}

/* ---- scene: work (the radio calls block, so "busy" goes up first and the job runs on the next tick) ---- */

static void ieee802154_scene_work_on_enter(void* context) {
    Ieee802154* app = context;
    static const char* const messages[] = {
        [Ieee802154JobScan] = "Scanning channels 11 to 26",
        [Ieee802154JobEnergy] = "Measuring channels 11 to 26",
        [Ieee802154JobRadio] = "Starting the radio",
    };
    app->job_started = false;
    loading_set_text(app->loading, messages[app->job]);
    view_dispatcher_switch_to_view(app->view_dispatcher, Ieee802154ViewLoading);
}

static bool ieee802154_scene_work_on_event(void* context, SceneManagerEvent event) {
    Ieee802154* app = context;
    if(event.type != SceneManagerEventTypeTick || app->job_started) {
        return false;
    }
    app->job_started = true;
    app->found = 0;
    furi_string_reset(app->text);
    app->radio_ok = furi_hal_h2_start();
    bool ok = app->radio_ok;
    if(ok && app->job == Ieee802154JobScan) {
        ok = furi_hal_h2_command("scan", ieee802154_scan_line, app, SCAN_TIMEOUT_MS);
        if(ok && app->found == 0) {
            furi_string_set(app->text, "No Zigbee or Thread network answered.");
        }
    } else if(ok && app->job == Ieee802154JobEnergy) {
        ok = furi_hal_h2_command("energy", ieee802154_energy_line, app, ENERGY_TIMEOUT_MS) && app->found > 0;
    }
    if(app->job == Ieee802154JobRadio) {
        scene_manager_next_scene(app->scene_manager, Ieee802154SceneRadio);
        return true;
    }
    furi_hal_h2_stop();
    if(!app->radio_ok) {
        furi_string_set(app->text, "The radio does not answer. It needs its firmware: see Radio firmware.");
    } else if(!ok) {
        furi_string_set(app->text, "The radio stopped answering part way.");
    }
    scene_manager_next_scene(app->scene_manager, Ieee802154SceneResult);
    return true;
}

static void ieee802154_scene_work_on_exit(void* context) {
    UNUSED(context);
}

/* ---- scene: result ---- */

static void ieee802154_scene_result_on_enter(void* context) {
    Ieee802154* app = context;
    text_box_reset(app->text_box);
    if(app->job == Ieee802154JobScan) {
        text_box_set_header(app->text_box, app->found == 1 ? "1 network" : "Networks");
    } else {
        text_box_set_header(app->text_box, "Channel energy");
    }
    text_box_set_text(app->text_box, furi_string_get_cstr(app->text));
    view_dispatcher_switch_to_view(app->view_dispatcher, Ieee802154ViewTextBox);
}

static bool ieee802154_scene_result_on_event(void* context, SceneManagerEvent event) {
    Ieee802154* app = context;
    if(event.type == SceneManagerEventTypeBack) {
        scene_manager_search_and_switch_to_previous_scene(app->scene_manager, Ieee802154SceneStart);
        return true;
    }
    return false;
}

static void ieee802154_scene_result_on_exit(void* context) {
    Ieee802154* app = context;
    text_box_reset(app->text_box);
}

/* ---- scene: radio (does it answer, and the way to load it) ---- */

static void ieee802154_scene_radio_on_enter(void* context) {
    Ieee802154* app = context;
    dialog_ex_reset(app->dialog_ex);
    dialog_ex_set_header(app->dialog_ex, "Radio firmware");
    if(app->radio_ok) {
        furi_string_printf(app->text, "The radio answers: %s.\nUse the bridge to load a newer build of firmware/h2.", furi_hal_h2_get_version());
    } else {
        furi_string_set(app->text, "The radio does not answer. A new board's radio is empty: load firmware/h2 through the bridge.");
    }
    furi_hal_h2_stop();
    dialog_ex_set_text(app->dialog_ex, furi_string_get_cstr(app->text));
    dialog_ex_set_center_button_text(app->dialog_ex, "Open bridge");
    dialog_ex_set_result_callback(app->dialog_ex, ieee802154_dialog_callback);
    dialog_ex_set_context(app->dialog_ex, app);
    view_dispatcher_switch_to_view(app->view_dispatcher, Ieee802154ViewDialogEx);
}

static bool ieee802154_scene_radio_on_event(void* context, SceneManagerEvent event) {
    Ieee802154* app = context;
    if(event.type == SceneManagerEventTypeBack) {
        scene_manager_search_and_switch_to_previous_scene(app->scene_manager, Ieee802154SceneStart);
        return true;
    }
    if(event.type == SceneManagerEventTypeCustom && event.event == Ieee802154CustomEventDialogCenter) {
        scene_manager_next_scene(app->scene_manager, Ieee802154SceneBridge);
        return true;
    }
    return false;
}

static void ieee802154_scene_radio_on_exit(void* context) {
    Ieee802154* app = context;
    dialog_ex_reset(app->dialog_ex);
}

/* ---- scene: bridge ---- */

static void ieee802154_scene_bridge_on_enter(void* context) {
    Ieee802154* app = context;
    const bool open = furi_hal_h2_bridge_start();
    dialog_ex_reset(app->dialog_ex);
    dialog_ex_set_header(app->dialog_ex, open ? "Bridge open" : "No bridge");
    dialog_ex_set_text(
        app->dialog_ex,
        open ? "The USB port now reaches the radio's boot loader. On the computer, in firmware/h2, run:\n"
               "idf.py -p PORT -b 115200 flash\nThen press Done." :
               "This target cannot bridge USB to the radio.");
    dialog_ex_set_center_button_text(app->dialog_ex, open ? "Done" : "OK");
    dialog_ex_set_result_callback(app->dialog_ex, ieee802154_dialog_callback);
    dialog_ex_set_context(app->dialog_ex, app);
    view_dispatcher_switch_to_view(app->view_dispatcher, Ieee802154ViewDialogEx);
}

static bool ieee802154_scene_bridge_on_event(void* context, SceneManagerEvent event) {
    Ieee802154* app = context;
    const bool leave = event.type == SceneManagerEventTypeBack ||
                       (event.type == SceneManagerEventTypeCustom && event.event == Ieee802154CustomEventDialogCenter);
    if(leave) {
        scene_manager_search_and_switch_to_previous_scene(app->scene_manager, Ieee802154SceneStart);
    }
    return leave;
}

static void ieee802154_scene_bridge_on_exit(void* context) {
    Ieee802154* app = context;
    furi_hal_h2_bridge_stop();
    furi_hal_h2_stop();
    dialog_ex_reset(app->dialog_ex);
}

/* ---- scene table ---- */

static const AppSceneOnEnterCallback ieee802154_on_enter_handlers[Ieee802154SceneNum] = {
#define X(name, id) [Ieee802154Scene##id] = ieee802154_scene_##name##_on_enter,
    IEEE802154_SCENES(X)
#undef X
};

static const AppSceneOnEventCallback ieee802154_on_event_handlers[Ieee802154SceneNum] = {
#define X(name, id) [Ieee802154Scene##id] = ieee802154_scene_##name##_on_event,
    IEEE802154_SCENES(X)
#undef X
};

static const AppSceneOnExitCallback ieee802154_on_exit_handlers[Ieee802154SceneNum] = {
#define X(name, id) [Ieee802154Scene##id] = ieee802154_scene_##name##_on_exit,
    IEEE802154_SCENES(X)
#undef X
};

static const SceneManagerHandlers ieee802154_scene_handlers = {
    .on_enter_handlers = ieee802154_on_enter_handlers,
    .on_event_handlers = ieee802154_on_event_handlers,
    .on_exit_handlers = ieee802154_on_exit_handlers,
    .scene_num = Ieee802154SceneNum,
};

/* ---- application ---- */

static bool ieee802154_custom_event_callback(void* context, uint32_t event) {
    Ieee802154* app = context;
    return scene_manager_handle_custom_event(app->scene_manager, event);
}

static bool ieee802154_back_event_callback(void* context) {
    Ieee802154* app = context;
    return scene_manager_handle_back_event(app->scene_manager);
}

static void ieee802154_tick_event_callback(void* context) {
    Ieee802154* app = context;
    scene_manager_handle_tick_event(app->scene_manager);
}

int32_t ieee802154_app(void* p) {
    UNUSED(p);
    Ieee802154* app = calloc(1, sizeof(Ieee802154));
    furi_check(app);
    app->text = furi_string_alloc();
    app->gui = furi_record_open(RECORD_GUI);
    app->view_dispatcher = view_dispatcher_alloc();
    app->scene_manager = scene_manager_alloc(&ieee802154_scene_handlers, app);
    view_dispatcher_set_event_callback_context(app->view_dispatcher, app);
    view_dispatcher_set_custom_event_callback(app->view_dispatcher, ieee802154_custom_event_callback);
    view_dispatcher_set_navigation_event_callback(app->view_dispatcher, ieee802154_back_event_callback);
    view_dispatcher_set_tick_event_callback(app->view_dispatcher, ieee802154_tick_event_callback, 100);

    app->submenu = submenu_alloc();
    app->loading = loading_alloc();
    app->text_box = text_box_alloc();
    app->dialog_ex = dialog_ex_alloc();
    view_dispatcher_add_view(app->view_dispatcher, Ieee802154ViewSubmenu, submenu_get_view(app->submenu));
    view_dispatcher_add_view(app->view_dispatcher, Ieee802154ViewLoading, loading_get_view(app->loading));
    view_dispatcher_add_view(app->view_dispatcher, Ieee802154ViewTextBox, text_box_get_view(app->text_box));
    view_dispatcher_add_view(app->view_dispatcher, Ieee802154ViewDialogEx, dialog_ex_get_view(app->dialog_ex));
    view_dispatcher_attach_to_gui(app->view_dispatcher, app->gui, ViewDispatcherTypeFullscreen);

    scene_manager_next_scene(app->scene_manager, Ieee802154SceneStart);
    view_dispatcher_run(app->view_dispatcher);

    scene_manager_stop(app->scene_manager);
    furi_hal_h2_stop();
    for(uint32_t view = Ieee802154ViewSubmenu; view <= Ieee802154ViewDialogEx; view++) {
        view_dispatcher_remove_view(app->view_dispatcher, view);
    }
    submenu_free(app->submenu);
    loading_free(app->loading);
    text_box_free(app->text_box);
    dialog_ex_free(app->dialog_ex);
    scene_manager_free(app->scene_manager);
    view_dispatcher_free(app->view_dispatcher);
    furi_record_close(RECORD_GUI);
    furi_string_free(app->text);
    free(app);
    return 0;
}
