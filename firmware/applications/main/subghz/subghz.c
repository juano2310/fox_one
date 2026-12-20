#include "subghz_i.h"

const uint32_t subghz_frequencies[SUBGHZ_FREQUENCY_COUNT] = {315000000, 433920000, 868350000, 915000000};

void subghz_format_frequency(FuriString* out, uint32_t hz) {
    furi_string_printf(out, "%lu.%02lu MHz", (unsigned long)(hz / 1000000), (unsigned long)((hz % 1000000) / 10000));
}

void subghz_frequency_text(VariableItem* item, uint8_t index, FuriString* text) {
    UNUSED(item);
    subghz_format_frequency(text, subghz_frequencies[index]);
}

void subghz_dialog_callback(DialogExResult result, void* context) {
    SubGhz* subghz = context;
    view_dispatcher_send_custom_event(subghz->view_dispatcher, SubGhzCustomEventDialogLeft + (uint32_t)result);
}

void subghz_show_done(SubGhz* subghz, bool ok, const char* message, uint32_t return_scene) {
    subghz->done_ok = ok;
    subghz->done_return_scene = return_scene;
    furi_string_set(subghz->text, message);
    scene_manager_next_scene(subghz->scene_manager, SubGhzSceneDone);
}

static bool subghz_custom_event_callback(void* context, uint32_t event) {
    SubGhz* subghz = context;
    return scene_manager_handle_custom_event(subghz->scene_manager, event);
}

static bool subghz_back_event_callback(void* context) {
    SubGhz* subghz = context;
    return scene_manager_handle_back_event(subghz->scene_manager);
}

static void subghz_tick_event_callback(void* context) {
    SubGhz* subghz = context;
    scene_manager_handle_tick_event(subghz->scene_manager);
}

static SubGhz* subghz_alloc(void) {
    SubGhz* subghz = calloc(1, sizeof(SubGhz));
    furi_check(subghz);
    subghz->text = furi_string_alloc();
    subghz->frequency_index = 1;

    subghz->gui = furi_record_open(RECORD_GUI);
    subghz->notifications = furi_record_open(RECORD_NOTIFICATION);
    subghz->view_dispatcher = view_dispatcher_alloc();
    subghz->scene_manager = scene_manager_alloc(&subghz_scene_handlers, subghz);
    view_dispatcher_set_event_callback_context(subghz->view_dispatcher, subghz);
    view_dispatcher_set_custom_event_callback(subghz->view_dispatcher, subghz_custom_event_callback);
    view_dispatcher_set_navigation_event_callback(subghz->view_dispatcher, subghz_back_event_callback);
    view_dispatcher_set_tick_event_callback(subghz->view_dispatcher, subghz_tick_event_callback, SUBGHZ_TICK_MS);

    subghz->submenu = submenu_alloc();
    view_dispatcher_add_view(subghz->view_dispatcher, SubGhzViewSubmenu, submenu_get_view(subghz->submenu));
    subghz->variable_item_list = variable_item_list_alloc();
    view_dispatcher_add_view(
        subghz->view_dispatcher,
        SubGhzViewVariableItemList,
        variable_item_list_get_view(subghz->variable_item_list));
    subghz->text_box = text_box_alloc();
    view_dispatcher_add_view(subghz->view_dispatcher, SubGhzViewTextBox, text_box_get_view(subghz->text_box));
    subghz->dialog_ex = dialog_ex_alloc();
    view_dispatcher_add_view(subghz->view_dispatcher, SubGhzViewDialogEx, dialog_ex_get_view(subghz->dialog_ex));

    subghz->text_input = text_input_alloc();
    view_dispatcher_add_view(subghz->view_dispatcher, SubGhzViewTextInput, text_input_get_view(subghz->text_input));
    subghz->popup = popup_alloc();
    view_dispatcher_add_view(subghz->view_dispatcher, SubGhzViewPopup, popup_get_view(subghz->popup));
    subghz->loading = loading_alloc();
    view_dispatcher_add_view(subghz->view_dispatcher, SubGhzViewLoading, loading_get_view(subghz->loading));

    view_dispatcher_attach_to_gui(subghz->view_dispatcher, subghz->gui, ViewDispatcherTypeFullscreen);
    return subghz;
}

static void subghz_free(SubGhz* subghz) {
    scene_manager_stop(subghz->scene_manager);
    furi_hal_subghz_idle();

    view_dispatcher_remove_view(subghz->view_dispatcher, SubGhzViewSubmenu);
    submenu_free(subghz->submenu);
    view_dispatcher_remove_view(subghz->view_dispatcher, SubGhzViewVariableItemList);
    variable_item_list_free(subghz->variable_item_list);
    view_dispatcher_remove_view(subghz->view_dispatcher, SubGhzViewTextBox);
    text_box_free(subghz->text_box);
    view_dispatcher_remove_view(subghz->view_dispatcher, SubGhzViewDialogEx);
    dialog_ex_free(subghz->dialog_ex);

    view_dispatcher_remove_view(subghz->view_dispatcher, SubGhzViewTextInput);
    text_input_free(subghz->text_input);
    view_dispatcher_remove_view(subghz->view_dispatcher, SubGhzViewPopup);
    popup_free(subghz->popup);
    view_dispatcher_remove_view(subghz->view_dispatcher, SubGhzViewLoading);
    loading_free(subghz->loading);
    scene_manager_free(subghz->scene_manager);
    view_dispatcher_free(subghz->view_dispatcher);
    furi_record_close(RECORD_GUI);
    furi_record_close(RECORD_NOTIFICATION);
    furi_string_free(subghz->text);
    free(subghz);
}

int32_t subghz_app(void* p) {
    UNUSED(p);
    SubGhz* subghz = subghz_alloc();
    scene_manager_next_scene(subghz->scene_manager, SubGhzSceneStart);
    view_dispatcher_run(subghz->view_dispatcher);
    subghz_free(subghz);
    return 0;
}
