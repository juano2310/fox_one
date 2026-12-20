#include "../subghz_i.h"

/* One key: just received (Save, Send) or opened from the card (Delete, Send). */

void subghz_scene_key_info_on_enter(void* context) {
    SubGhz* subghz = context;
    DialogEx* dialog = subghz->dialog_ex;
    const SubGhzKey* key = &subghz->key;
    dialog_ex_reset(dialog);
    furi_string_printf(subghz->text, "%s %u bit", key->protocol, key->bits);
    dialog_ex_set_header(dialog, furi_string_get_cstr(subghz->text));
    furi_string_printf(subghz->text, "Key %0*llX\nTE %lu us\n", (key->bits + 3) / 4, (unsigned long long)key->key, (unsigned long)key->te);
    furi_string_cat_printf(
        subghz->text,
        "%lu.%02lu MHz",
        (unsigned long)(key->frequency / 1000000),
        (unsigned long)((key->frequency % 1000000) / 10000));
    if(subghz->key_from_file) {
        furi_string_cat_printf(subghz->text, "\nFile %s", subghz->name);
        dialog_ex_set_left_button_text(dialog, "Delete");
    } else {
        dialog_ex_set_center_button_text(dialog, "Save");
    }
    dialog_ex_set_right_button_text(dialog, "Send");
    dialog_ex_set_text(dialog, furi_string_get_cstr(subghz->text));
    dialog_ex_set_result_callback(dialog, subghz_dialog_callback);
    dialog_ex_set_context(dialog, subghz);
    view_dispatcher_switch_to_view(subghz->view_dispatcher, SubGhzViewDialogEx);
}

bool subghz_scene_key_info_on_event(void* context, SceneManagerEvent event) {
    SubGhz* subghz = context;
    if(event.type != SceneManagerEventTypeCustom) {
        return false;
    }
    switch(event.event) {
    case SubGhzCustomEventDialogLeft:
        scene_manager_next_scene(subghz->scene_manager, SubGhzSceneDelete);
        return true;
    case SubGhzCustomEventDialogCenter:
        scene_manager_next_scene(subghz->scene_manager, SubGhzSceneSaveName);
        return true;
    case SubGhzCustomEventDialogRight:
        if(furi_hal_subghz_is_tx_allowed(subghz->key.frequency)) {
            scene_manager_next_scene(subghz->scene_manager, SubGhzSceneTransmit);
        } else {
            subghz_show_done(subghz, false, "Sending is not allowed on this frequency", SubGhzSceneKeyInfo);
        }
        return true;
    default:
        return false;
    }
}

void subghz_scene_key_info_on_exit(void* context) {
    SubGhz* subghz = context;
    dialog_ex_reset(subghz->dialog_ex);
}
