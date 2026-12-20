#include "../subghz_i.h"

void subghz_scene_delete_on_enter(void* context) {
    SubGhz* subghz = context;
    dialog_ex_reset(subghz->dialog_ex);
    dialog_ex_set_header(subghz->dialog_ex, "Delete key?");
    dialog_ex_set_text(subghz->dialog_ex, subghz->name);
    dialog_ex_set_left_button_text(subghz->dialog_ex, "Cancel");
    dialog_ex_set_right_button_text(subghz->dialog_ex, "Delete");
    dialog_ex_set_result_callback(subghz->dialog_ex, subghz_dialog_callback);
    dialog_ex_set_context(subghz->dialog_ex, subghz);
    view_dispatcher_switch_to_view(subghz->view_dispatcher, SubGhzViewDialogEx);
}

bool subghz_scene_delete_on_event(void* context, SceneManagerEvent event) {
    SubGhz* subghz = context;
    if(event.type != SceneManagerEventTypeCustom) {
        return false;
    }
    if(event.event == SubGhzCustomEventDialogLeft) {
        scene_manager_previous_scene(subghz->scene_manager);
        return true;
    }
    if(event.event == SubGhzCustomEventDialogRight) {
        char path[STORAGE_PATH_MAX];
        const bool ok = storage_build_path(path, sizeof(path), SUBGHZ_FOLDER, subghz->name, SUBGHZ_EXTENSION) &&
                        storage_remove(path);
        subghz_show_done(subghz, ok, ok ? "Deleted" : "Could not delete", SubGhzSceneSaved);
        return true;
    }
    return false;
}

void subghz_scene_delete_on_exit(void* context) {
    SubGhz* subghz = context;
    dialog_ex_reset(subghz->dialog_ex);
}
