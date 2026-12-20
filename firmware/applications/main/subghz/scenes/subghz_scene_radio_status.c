#include "../subghz_i.h"

/* Probes both CC1101 modules and shows what they report. */

static void subghz_scene_radio_status_line(FuriString* out, const char* label, FuriHalSubGhzRadio radio) {
    uint8_t partnum = 0;
    uint8_t version = 0;
    if(furi_hal_subghz_probe(radio, &partnum, &version)) {
        furi_string_cat_printf(out, "%s  CC1101  part 0x%02X  version 0x%02X  OK\n", label, partnum, version);
    } else {
        furi_string_cat_printf(out, "%s  no answer\n", label);
    }
}

void subghz_scene_radio_status_on_enter(void* context) {
    SubGhz* subghz = context;
    furi_string_reset(subghz->text);
    subghz_scene_radio_status_line(subghz->text, "433 MHz", FuriHalSubGhzRadio433);
    subghz_scene_radio_status_line(subghz->text, "915 MHz", FuriHalSubGhzRadio915);
    text_box_reset(subghz->text_box);
    text_box_set_header(subghz->text_box, "Radio status");
    text_box_set_text(subghz->text_box, furi_string_get_cstr(subghz->text));
    view_dispatcher_switch_to_view(subghz->view_dispatcher, SubGhzViewTextBox);
}

bool subghz_scene_radio_status_on_event(void* context, SceneManagerEvent event) {
    UNUSED(context);
    UNUSED(event);
    return false;
}

void subghz_scene_radio_status_on_exit(void* context) {
    SubGhz* subghz = context;
    text_box_reset(subghz->text_box);
}
