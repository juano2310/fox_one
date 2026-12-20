#include "../subghz_i.h"

typedef enum {
    SubmenuIndexRssi,
    SubmenuIndexRadioStatus,
    SubmenuIndexRead,
    SubmenuIndexSaved,
} SubmenuIndex;

static void subghz_scene_start_submenu_callback(void* context, uint32_t index) {
    SubGhz* subghz = context;
    view_dispatcher_send_custom_event(subghz->view_dispatcher, index);
}

void subghz_scene_start_on_enter(void* context) {
    SubGhz* subghz = context;
    Submenu* submenu = subghz->submenu;
    submenu_reset(submenu);
    submenu_set_header(submenu, "Sub-GHz");
    submenu_add_item(submenu, "Read", SubmenuIndexRead, subghz_scene_start_submenu_callback, subghz);
    submenu_add_item(submenu, "Saved", SubmenuIndexSaved, subghz_scene_start_submenu_callback, subghz);
    submenu_add_item(submenu, "RSSI meter", SubmenuIndexRssi, subghz_scene_start_submenu_callback, subghz);
    submenu_add_item(submenu, "Radio status", SubmenuIndexRadioStatus, subghz_scene_start_submenu_callback, subghz);
    submenu_set_selected_item(submenu, scene_manager_get_scene_state(subghz->scene_manager, SubGhzSceneStart));
    view_dispatcher_switch_to_view(subghz->view_dispatcher, SubGhzViewSubmenu);
}

bool subghz_scene_start_on_event(void* context, SceneManagerEvent event) {
    SubGhz* subghz = context;
    if(event.type != SceneManagerEventTypeCustom) {
        return false;
    }
    scene_manager_set_scene_state(subghz->scene_manager, SubGhzSceneStart, event.event);
    switch(event.event) {
    case SubmenuIndexRssi:
        scene_manager_next_scene(subghz->scene_manager, SubGhzSceneRssi);
        return true;
    case SubmenuIndexRadioStatus:
        scene_manager_next_scene(subghz->scene_manager, SubGhzSceneRadioStatus);
        return true;
    case SubmenuIndexRead:
        scene_manager_next_scene(subghz->scene_manager, SubGhzSceneRead);
        return true;
    case SubmenuIndexSaved:
        scene_manager_next_scene(subghz->scene_manager, SubGhzSceneSaved);
        return true;
    default:
        return false;
    }
}

void subghz_scene_start_on_exit(void* context) {
    SubGhz* subghz = context;
    submenu_reset(subghz->submenu);
}
