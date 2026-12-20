#include "../subghz_i.h"

/* Ask for a name and write the key to /ext/subghz/<name>.sub. */

static void subghz_scene_save_name_callback(void* context) {
    SubGhz* subghz = context;
    view_dispatcher_send_custom_event(subghz->view_dispatcher, SubGhzCustomEventTextDone);
}

void subghz_scene_save_name_on_enter(void* context) {
    SubGhz* subghz = context;
    snprintf(subghz->name, sizeof(subghz->name), "%.9s_%llX", subghz->key.protocol, (unsigned long long)subghz->key.key);
    text_input_reset(subghz->text_input);
    text_input_set_header_text(subghz->text_input, "Name the key");
    text_input_set_result_callback(
        subghz->text_input, subghz_scene_save_name_callback, subghz, subghz->name, sizeof(subghz->name), false);
    view_dispatcher_switch_to_view(subghz->view_dispatcher, SubGhzViewTextInput);
}

bool subghz_scene_save_name_on_event(void* context, SceneManagerEvent event) {
    SubGhz* subghz = context;
    if(event.type != SceneManagerEventTypeCustom || event.event != SubGhzCustomEventTextDone) {
        return false;
    }
    char path[STORAGE_PATH_MAX];
    if(!storage_build_path(path, sizeof(path), SUBGHZ_FOLDER, subghz->name, SUBGHZ_EXTENSION)) {
        subghz_show_done(subghz, false, "That name cannot be used", SubGhzSceneKeyInfo);
    } else if(storage_file_exists(path)) {
        subghz_show_done(subghz, false, "A key with that name exists", SubGhzSceneKeyInfo);
    } else if(storage_ensure_folder(SUBGHZ_FOLDER) && subghz_key_save(&subghz->key, path)) {
        subghz_show_done(subghz, true, "Saved", SubGhzSceneStart);
    } else {
        subghz_show_done(subghz, false, "Could not write to the SD card", SubGhzSceneKeyInfo);
    }
    return true;
}

void subghz_scene_save_name_on_exit(void* context) {
    SubGhz* subghz = context;
    text_input_reset(subghz->text_input);
}
