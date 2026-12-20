#include <furi.h>
#include <furi_hal.h>
#include <gui/gui.h>
#include <gui/modules/text_box.h>
#include <gui/view_dispatcher.h>
#include <power/power.h>
#include <storage/storage.h>

/* About: what this device is and what state it is in. */

typedef enum {
    AboutViewTextBox,
} AboutView;

int32_t about_settings_app(void* p) {
    UNUSED(p);
    Gui* gui = furi_record_open(RECORD_GUI);
    ViewDispatcher* view_dispatcher = view_dispatcher_alloc();
    TextBox* text_box = text_box_alloc();
    FuriString* text = furi_string_alloc();

    PowerInfo power;
    power_get_info(furi_record_open(RECORD_POWER), &power);
    furi_record_close(RECORD_POWER);
    const bool sd_present = storage_sd_is_present(furi_record_open(RECORD_STORAGE));
    furi_record_close(RECORD_STORAGE);

    furi_string_printf(
        text,
        "%s\nFirmware %s\nTarget %s\nProtocol %d\n\n",
        furi_hal_version_get_name(),
        furi_hal_version_get_firmware_version(),
        furi_hal_version_get_target(),
        furi_hal_version_get_api());
    if(power.gauge_present) {
        furi_string_cat_printf(
            text,
            "Battery %u%%, %u mV%s\n",
            power.percent,
            power.millivolts,
            power.charging ? ", charging" : "");
    } else {
        furi_string_cat(text, "Battery gauge not answering\n");
    }
    furi_string_cat_printf(text, "SD card %s\n", sd_present ? "mounted at /ext" : "absent");
    if(furi_hal_bt_get_passkey() != 0) {
        /* Only a phone that has already paired can read this: it is for adding another one. */
        furi_string_cat_printf(text, "Pairing code %06lu\n", (unsigned long)furi_hal_bt_get_passkey());
    }

    text_box_set_header(text_box, "About");
    text_box_set_text(text_box, furi_string_get_cstr(text));
    view_dispatcher_add_view(view_dispatcher, AboutViewTextBox, text_box_get_view(text_box));
    view_dispatcher_attach_to_gui(view_dispatcher, gui, ViewDispatcherTypeFullscreen);
    view_dispatcher_switch_to_view(view_dispatcher, AboutViewTextBox);
    /* Nothing handles Back here, so Back closes the app. */
    view_dispatcher_run(view_dispatcher);

    view_dispatcher_remove_view(view_dispatcher, AboutViewTextBox);
    text_box_free(text_box);
    view_dispatcher_free(view_dispatcher);
    furi_string_free(text);
    furi_record_close(RECORD_GUI);
    return 0;
}
