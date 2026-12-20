#include "../subghz_i.h"

/* The keys on the card. Picking one opens it. */

static void subghz_scene_saved_submenu_callback(void* context, uint32_t index) {
    SubGhz* subghz = context;
    view_dispatcher_send_custom_event(subghz->view_dispatcher, index);
}

void subghz_scene_saved_on_enter(void* context) {
    SubGhz* subghz = context;
    subghz->saved_count = storage_list_files(SUBGHZ_FOLDER, SUBGHZ_EXTENSION, subghz->saved, SUBGHZ_SAVED_MAX);
    if(subghz->saved_count == 0) {
        dialog_ex_reset(subghz->dialog_ex);
        dialog_ex_set_header(subghz->dialog_ex, "Saved");
        dialog_ex_set_text(subghz->dialog_ex, "No keys saved yet. Read one and save it, or copy .sub files to /subghz on the SD card.");
        dialog_ex_set_center_button_text(subghz->dialog_ex, "OK");
        dialog_ex_set_result_callback(subghz->dialog_ex, subghz_dialog_callback);
        dialog_ex_set_context(subghz->dialog_ex, subghz);
        view_dispatcher_switch_to_view(subghz->view_dispatcher, SubGhzViewDialogEx);
        return;
    }
    submenu_reset(subghz->submenu);
    submenu_set_header(subghz->submenu, "Saved");
    for(size_t i = 0; i < subghz->saved_count; i++) {
        submenu_add_item(subghz->submenu, subghz->saved[i], (uint32_t)i, subghz_scene_saved_submenu_callback, subghz);
    }
    view_dispatcher_switch_to_view(subghz->view_dispatcher, SubGhzViewSubmenu);
}

bool subghz_scene_saved_on_event(void* context, SceneManagerEvent event) {
    SubGhz* subghz = context;
    if(event.type != SceneManagerEventTypeCustom) {
        return false;
    }
    if(event.event == SubGhzCustomEventDialogCenter) {
        scene_manager_previous_scene(subghz->scene_manager);
        return true;
    }
    if(event.event >= subghz->saved_count) {
        return false;
    }
    char path[STORAGE_PATH_MAX];
    strlcpy(subghz->name, subghz->saved[event.event], sizeof(subghz->name));
    if(storage_build_path(path, sizeof(path), SUBGHZ_FOLDER, subghz->name, SUBGHZ_EXTENSION) &&
       subghz_key_load(&subghz->key, path)) {
        subghz->key_from_file = true;
        scene_manager_next_scene(subghz->scene_manager, SubGhzSceneKeyInfo);
    } else {
        /* A raw recording, another protocol or another modulation. */
        subghz_show_done(subghz, false, "This kind of file is not supported yet", SubGhzSceneSaved);
    }
    return true;
}

void subghz_scene_saved_on_exit(void* context) {
    SubGhz* subghz = context;
    submenu_reset(subghz->submenu);
    dialog_ex_reset(subghz->dialog_ex);
}
