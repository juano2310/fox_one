#include "../nfc_i.h"

/* Shows what the card said about itself. */

static void nfc_scene_read_success_dialog_callback(DialogExResult result, void* context) {
    Nfc* nfc = context;
    UNUSED(result);
    view_dispatcher_send_custom_event(nfc->view_dispatcher, NfcCustomEventViewDone);
}

void nfc_scene_read_success_on_enter(void* context) {
    Nfc* nfc = context;
    const FuriHalNfcTargetA* target = &nfc->target;

    furi_string_set(nfc->text, "UID");
    for(uint8_t i = 0; i < target->uid_length; i++) {
        furi_string_cat_printf(nfc->text, " %02X", target->uid[i]);
    }
    furi_string_cat_printf(nfc->text, "\nATQA %02X %02X   SAK %02X", target->atqa[0], target->atqa[1], target->sak);

    DialogEx* dialog_ex = nfc->dialog_ex;
    dialog_ex_reset(dialog_ex);
    dialog_ex_set_header(dialog_ex, "ISO 14443-A");
    dialog_ex_set_text(dialog_ex, furi_string_get_cstr(nfc->text));
    dialog_ex_set_center_button_text(dialog_ex, "Done");
    dialog_ex_set_result_callback(dialog_ex, nfc_scene_read_success_dialog_callback);
    dialog_ex_set_context(dialog_ex, nfc);
    view_dispatcher_switch_to_view(nfc->view_dispatcher, NfcViewDialogEx);
}

bool nfc_scene_read_success_on_event(void* context, SceneManagerEvent event) {
    Nfc* nfc = context;
    const bool done = event.type == SceneManagerEventTypeCustom && event.event == NfcCustomEventViewDone;
    if(done || event.type == SceneManagerEventTypeBack) {
        /* Skip the waiting scene on the way back. */
        scene_manager_search_and_switch_to_previous_scene(nfc->scene_manager, NfcSceneStart);
        return true;
    }
    return false;
}

void nfc_scene_read_success_on_exit(void* context) {
    Nfc* nfc = context;
    dialog_ex_reset(nfc->dialog_ex);
}
