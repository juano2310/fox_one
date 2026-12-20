#include "../nfc_i.h"

typedef enum {
    SubmenuIndexRead,
    SubmenuIndexReaderInfo,
} SubmenuIndex;

static void nfc_scene_start_submenu_callback(void* context, uint32_t index) {
    Nfc* nfc = context;
    view_dispatcher_send_custom_event(nfc->view_dispatcher, index);
}

void nfc_scene_start_on_enter(void* context) {
    Nfc* nfc = context;
    Submenu* submenu = nfc->submenu;
    submenu_reset(submenu);
    submenu_set_header(submenu, "NFC");
    submenu_add_item(submenu, "Read card", SubmenuIndexRead, nfc_scene_start_submenu_callback, nfc);
    submenu_add_item(submenu, "Reader info", SubmenuIndexReaderInfo, nfc_scene_start_submenu_callback, nfc);
    submenu_set_selected_item(submenu, scene_manager_get_scene_state(nfc->scene_manager, NfcSceneStart));
    view_dispatcher_switch_to_view(nfc->view_dispatcher, NfcViewSubmenu);
}

bool nfc_scene_start_on_event(void* context, SceneManagerEvent event) {
    Nfc* nfc = context;
    if(event.type != SceneManagerEventTypeCustom) {
        return false;
    }
    scene_manager_set_scene_state(nfc->scene_manager, NfcSceneStart, event.event);
    if(event.event == SubmenuIndexRead) {
        scene_manager_next_scene(nfc->scene_manager, NfcSceneRead);
        return true;
    }
    if(event.event == SubmenuIndexReaderInfo) {
        scene_manager_next_scene(nfc->scene_manager, NfcSceneReaderInfo);
        return true;
    }
    return false;
}

void nfc_scene_start_on_exit(void* context) {
    Nfc* nfc = context;
    submenu_reset(nfc->submenu);
}
