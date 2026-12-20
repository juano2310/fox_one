#include "../nfc_i.h"

/* Wakes the NFC controller and shows its firmware version. */

static void nfc_scene_reader_info_dialog_callback(DialogExResult result, void* context) {
    Nfc* nfc = context;
    UNUSED(result);
    view_dispatcher_send_custom_event(nfc->view_dispatcher, NfcCustomEventViewDone);
}

void nfc_scene_reader_info_on_enter(void* context) {
    Nfc* nfc = context;
    uint8_t ic = 0;
    uint8_t major = 0;
    uint8_t minor = 0;
    if(furi_hal_nfc_start() && furi_hal_nfc_get_version(&ic, &major, &minor)) {
        furi_string_printf(nfc->text, "PN5%02X, firmware %u.%u", ic, major, minor);
    } else {
        furi_string_set(nfc->text, "The NFC controller did not answer.");
    }
    furi_hal_nfc_stop();

    DialogEx* dialog_ex = nfc->dialog_ex;
    dialog_ex_reset(dialog_ex);
    dialog_ex_set_header(dialog_ex, "Reader");
    dialog_ex_set_text(dialog_ex, furi_string_get_cstr(nfc->text));
    dialog_ex_set_center_button_text(dialog_ex, "OK");
    dialog_ex_set_result_callback(dialog_ex, nfc_scene_reader_info_dialog_callback);
    dialog_ex_set_context(dialog_ex, nfc);
    view_dispatcher_switch_to_view(nfc->view_dispatcher, NfcViewDialogEx);
}

bool nfc_scene_reader_info_on_event(void* context, SceneManagerEvent event) {
    Nfc* nfc = context;
    if(event.type == SceneManagerEventTypeCustom && event.event == NfcCustomEventViewDone) {
        scene_manager_previous_scene(nfc->scene_manager);
        return true;
    }
    return false;
}

void nfc_scene_reader_info_on_exit(void* context) {
    Nfc* nfc = context;
    dialog_ex_reset(nfc->dialog_ex);
}
