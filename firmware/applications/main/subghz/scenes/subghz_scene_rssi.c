#include "../subghz_i.h"

/* Live signal strength at one of a few preset frequencies. The scene tunes
 * the radio that covers the frequency and refreshes the reading on each tick. */

static void subghz_scene_rssi_tune(SubGhz* subghz) {
    /* Flipper's sequence: reset, preset, frequency (which picks the radio), receive. */
    const uint32_t frequency = subghz_frequencies[subghz->frequency_index];
    if(!furi_hal_subghz_is_frequency_valid(frequency)) {
        variable_item_set_current_value_text(subghz->rssi_item, "no radio");
        return;
    }
    furi_hal_subghz_idle();
    furi_hal_subghz_load_custom_preset(subghz_device_cc1101_preset_ook_650khz_async_regs);
    furi_hal_subghz_set_frequency_and_path(frequency);
    furi_hal_subghz_rx();
}

static void subghz_scene_rssi_frequency_changed(VariableItem* item) {
    SubGhz* subghz = variable_item_get_context(item);
    subghz->frequency_index = variable_item_get_current_value_index(item);
    subghz_format_frequency(subghz->text, subghz_frequencies[subghz->frequency_index]);
    variable_item_set_current_value_text(item, furi_string_get_cstr(subghz->text));
    subghz_scene_rssi_tune(subghz);
}

void subghz_scene_rssi_on_enter(void* context) {
    SubGhz* subghz = context;
    VariableItemList* list = subghz->variable_item_list;
    variable_item_list_reset(list);
    variable_item_list_set_header(list, "RSSI meter");

    VariableItem* frequency =
        variable_item_list_add(list, "Frequency", SUBGHZ_FREQUENCY_COUNT, subghz_scene_rssi_frequency_changed, subghz);
    variable_item_set_current_value_index(frequency, subghz->frequency_index);
    subghz_format_frequency(subghz->text, subghz_frequencies[subghz->frequency_index]);
    variable_item_set_current_value_text(frequency, furi_string_get_cstr(subghz->text));
    variable_item_set_values_text_callback(frequency, subghz_frequency_text);

    subghz->rssi_item = variable_item_list_add(list, "RSSI", 1, NULL, subghz);
    variable_item_set_current_value_text(subghz->rssi_item, "...");

    subghz_scene_rssi_tune(subghz);
    view_dispatcher_switch_to_view(subghz->view_dispatcher, SubGhzViewVariableItemList);
}

bool subghz_scene_rssi_on_event(void* context, SceneManagerEvent event) {
    SubGhz* subghz = context;
    if(event.type == SceneManagerEventTypeTick) {
        if(++subghz->ticks % 5 != 0) {
            return true; /* two readings a second are plenty */
        }
        furi_string_printf(subghz->text, "%d dBm", (int)furi_hal_subghz_get_rssi());
        variable_item_set_current_value_text(subghz->rssi_item, furi_string_get_cstr(subghz->text));
        return true;
    }
    return false;
}

void subghz_scene_rssi_on_exit(void* context) {
    SubGhz* subghz = context;
    furi_hal_subghz_idle();
    subghz->rssi_item = NULL;
    variable_item_list_reset(subghz->variable_item_list);
}
