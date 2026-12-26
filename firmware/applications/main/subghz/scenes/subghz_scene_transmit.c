#include "../subghz_i.h"

/* Send the key in hand. The radio call blocks for about half a second, so the
 * "Sending" view goes up first and the work is done on the next tick. */

void subghz_scene_transmit_on_enter(void* context) {
    SubGhz* subghz = context;
    loading_set_text(subghz->loading, "Sending");
    scene_manager_set_scene_state(subghz->scene_manager, SubGhzSceneTransmit, 0);
    view_dispatcher_switch_to_view(subghz->view_dispatcher, SubGhzViewLoading);
}

bool subghz_scene_transmit_on_event(void* context, SceneManagerEvent event) {
    SubGhz* subghz = context;
    if(event.type == SceneManagerEventTypeBack) {
        return true; /* nothing to go back to until it is sent */
    }
    if(event.type != SceneManagerEventTypeTick ||
       scene_manager_get_scene_state(subghz->scene_manager, SubGhzSceneTransmit) != 0) {
        return false;
    }
    scene_manager_set_scene_state(subghz->scene_manager, SubGhzSceneTransmit, 1);
    int32_t timings[2 * 64 + 2];
    const size_t count = subghz_key_encode(&subghz->key, timings, COUNT_OF(timings));
    const bool ok = count > 0 && furi_hal_subghz_tx_timings(subghz->key.frequency, timings, count, SUBGHZ_TX_REPEAT);
    notification_message(subghz->notifications, ok ? &sequence_success : &sequence_error);
    subghz_show_done(subghz, ok, ok ? "Sent" : "The radio did not send", SubGhzSceneKeyInfo);
    return true;
}

void subghz_scene_transmit_on_exit(void* context) {
    UNUSED(context);
}
