#include "../nfc_i.h"

/* Waits for an ISO 14443-A card. The worker thread does the polling and
 * reports back with a custom event. */

static void nfc_scene_read_popup_callback(void* context) {
    Nfc* nfc = context;
    view_dispatcher_send_custom_event(nfc->view_dispatcher, NfcCustomEventViewDone);
}

void nfc_scene_read_on_enter(void* context) {
    Nfc* nfc = context;
    loading_set_text(nfc->loading, "Hold a card to the back of the device");
    view_dispatcher_switch_to_view(nfc->view_dispatcher, NfcViewLoading);
    nfc_worker_start(nfc);
}

bool nfc_scene_read_on_event(void* context, SceneManagerEvent event) {
    Nfc* nfc = context;
    if(event.type != SceneManagerEventTypeCustom) {
        return false;
    }
    if(event.event == NfcCustomEventCardFound) {
        notification_message(nfc->notifications, &sequence_success);
        scene_manager_next_scene(nfc->scene_manager, NfcSceneReadSuccess);
        return true;
    }
    if(event.event == NfcCustomEventReaderFailed) {
        notification_message(nfc->notifications, &sequence_error);
        popup_reset(nfc->popup);
        popup_set_icon(nfc->popup, PopupIconError);
        popup_set_header(nfc->popup, "No reader");
        popup_set_text(nfc->popup, "The PN532 did not answer.");
        popup_set_callback(nfc->popup, nfc_scene_read_popup_callback);
        popup_set_context(nfc->popup, nfc);
        popup_set_timeout(nfc->popup, 3000);
        popup_enable_timeout(nfc->popup);
        view_dispatcher_switch_to_view(nfc->view_dispatcher, NfcViewPopup);
        return true;
    }
    if(event.event == NfcCustomEventViewDone) {
        scene_manager_previous_scene(nfc->scene_manager);
        return true;
    }
    return false;
}

void nfc_scene_read_on_exit(void* context) {
    Nfc* nfc = context;
    nfc_worker_stop(nfc);
    popup_reset(nfc->popup);
}
