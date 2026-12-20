#include "../subghz_i.h"

/* A short message (set up by subghz_show_done) that closes by itself. */

static void subghz_scene_done_popup_callback(void* context) {
    SubGhz* subghz = context;
    view_dispatcher_send_custom_event(subghz->view_dispatcher, SubGhzCustomEventPopupDone);
}

void subghz_scene_done_on_enter(void* context) {
    SubGhz* subghz = context;
    popup_reset(subghz->popup);
    popup_set_header(subghz->popup, subghz->done_ok ? "Done" : "Problem");
    popup_set_text(subghz->popup, furi_string_get_cstr(subghz->text));
    popup_set_icon(subghz->popup, subghz->done_ok ? PopupIconOk : PopupIconError);
    popup_set_timeout(subghz->popup, subghz->done_ok ? 1200 : 3000);
    popup_enable_timeout(subghz->popup);
    popup_set_callback(subghz->popup, subghz_scene_done_popup_callback);
    popup_set_context(subghz->popup, subghz);
    view_dispatcher_switch_to_view(subghz->view_dispatcher, SubGhzViewPopup);
}

bool subghz_scene_done_on_event(void* context, SceneManagerEvent event) {
    SubGhz* subghz = context;
    const bool leave = event.type == SceneManagerEventTypeBack ||
                       (event.type == SceneManagerEventTypeCustom && event.event == SubGhzCustomEventPopupDone);
    if(leave) {
        if(!scene_manager_search_and_switch_to_previous_scene(subghz->scene_manager, subghz->done_return_scene)) {
            scene_manager_previous_scene(subghz->scene_manager);
        }
    }
    return leave;
}

void subghz_scene_done_on_exit(void* context) {
    SubGhz* subghz = context;
    popup_reset(subghz->popup);
}
