#include "../subghz_i.h"

/* Read: listen at one frequency and decode what remotes send. The radio hands
 * over raw pulse timings; each tick drains them into the protocol decoder. */

#define READ_BATCH 256
#define READ_BATCHES_PER_TICK 16

static void subghz_scene_read_start(SubGhz* subghz, VariableItem* status) {
    subghz_princeton_decoder_reset(&subghz->decoder);
    const bool ok = furi_hal_subghz_start_async_rx(subghz_frequencies[subghz->frequency_index]);
    variable_item_set_current_value_text(status, ok ? "Listening" : "No radio");
}

static void subghz_scene_read_frequency_changed(VariableItem* item) {
    SubGhz* subghz = variable_item_get_context(item);
    subghz->frequency_index = variable_item_get_current_value_index(item);
    subghz_format_frequency(subghz->text, subghz_frequencies[subghz->frequency_index]);
    variable_item_set_current_value_text(item, furi_string_get_cstr(subghz->text));
    subghz_scene_read_start(subghz, subghz->rssi_item);
}

void subghz_scene_read_on_enter(void* context) {
    SubGhz* subghz = context;
    VariableItemList* list = subghz->variable_item_list;
    variable_item_list_reset(list);
    variable_item_list_set_header(list, "Read");
    VariableItem* frequency =
        variable_item_list_add(list, "Frequency", SUBGHZ_FREQUENCY_COUNT, subghz_scene_read_frequency_changed, subghz);
    variable_item_set_current_value_index(frequency, subghz->frequency_index);
    subghz_format_frequency(subghz->text, subghz_frequencies[subghz->frequency_index]);
    variable_item_set_current_value_text(frequency, furi_string_get_cstr(subghz->text));
    variable_item_set_values_text_callback(frequency, subghz_frequency_text);
    subghz->rssi_item = variable_item_list_add(list, "Status", 1, NULL, subghz);
    subghz_scene_read_start(subghz, subghz->rssi_item);
    view_dispatcher_switch_to_view(subghz->view_dispatcher, SubGhzViewVariableItemList);
}

bool subghz_scene_read_on_event(void* context, SceneManagerEvent event) {
    SubGhz* subghz = context;
    if(event.type != SceneManagerEventTypeTick) {
        return false;
    }
    int32_t* timings = malloc(READ_BATCH * sizeof(int32_t));
    furi_check(timings);
    bool found = false;
    for(int batch = 0; batch < READ_BATCHES_PER_TICK && !found; batch++) {
        const size_t count = furi_hal_subghz_async_rx_read(timings, READ_BATCH, 0);
        if(count == 0) {
            break;
        }
        for(size_t i = 0; i < count && !found; i++) {
            const bool level = timings[i] > 0;
            const uint32_t duration = (uint32_t)(level ? timings[i] : -timings[i]);
            found = subghz_princeton_decoder_feed(&subghz->decoder, level, duration, &subghz->key);
        }
    }
    free(timings);
    if(found) {
        subghz->key.frequency = subghz_frequencies[subghz->frequency_index];
        subghz->key_from_file = false;
        notification_message(subghz->notifications, &sequence_success);
        scene_manager_next_scene(subghz->scene_manager, SubGhzSceneKeyInfo);
    }
    return true;
}

void subghz_scene_read_on_exit(void* context) {
    SubGhz* subghz = context;
    furi_hal_subghz_stop_async_rx();
    subghz->rssi_item = NULL;
    variable_item_list_reset(subghz->variable_item_list);
}
