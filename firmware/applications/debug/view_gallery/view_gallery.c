#include <string.h>

#include <furi.h>
#include <gui/gui.h>
#include <gui/modules/dialog_ex.h>
#include <gui/modules/loading.h>
#include <gui/modules/popup.h>
#include <gui/modules/submenu.h>
#include <gui/modules/text_box.h>
#include <gui/modules/text_input.h>
#include <gui/modules/variable_item_list.h>
#include <gui/view_dispatcher.h>

/* View Gallery: one screen of every view module, so a phone renderer can be
 * checked against the real firmware without touching any radio. */

typedef enum {
    GalleryViewMenu,
    GalleryViewDialog,
    GalleryViewPopup,
    GalleryViewTextInput,
    GalleryViewList,
    GalleryViewTextBox,
    GalleryViewLoading,
} GalleryView;

typedef enum {
    GalleryEventShowMenu = 100,
    GalleryEventTextEntered,
} GalleryEvent;

#define GALLERY_NAME_SIZE 32

typedef struct {
    ViewDispatcher* view_dispatcher;
    Submenu* submenu;
    DialogEx* dialog_ex;
    Popup* popup;
    TextInput* text_input;
    VariableItemList* list;
    TextBox* text_box;
    Loading* loading;
    FuriString* text;
    char name[GALLERY_NAME_SIZE];
    uint32_t presses;
} Gallery;

static const char* const gallery_levels[] = {"Low", "Medium", "High"};

static uint32_t gallery_back_to_menu(void* context) {
    UNUSED(context);
    return GalleryViewMenu;
}

static uint32_t gallery_exit(void* context) {
    UNUSED(context);
    return VIEW_NONE;
}

static void gallery_menu_callback(void* context, uint32_t index) {
    Gallery* gallery = context;
    /* The menu index is the id of the view to show. */
    view_dispatcher_switch_to_view(gallery->view_dispatcher, index);
}

static void gallery_dialog_callback(DialogExResult result, void* context) {
    Gallery* gallery = context;
    static const char* const names[] = {"left", "center", "right"};
    gallery->presses++;
    furi_string_printf(gallery->text, "Last button: %s\nPresses: %lu", names[result], (unsigned long)gallery->presses);
    dialog_ex_set_text(gallery->dialog_ex, furi_string_get_cstr(gallery->text));
}

/* Runs in the popup's timer thread or on the phone's OK, so it only posts an event. */
static void gallery_popup_callback(void* context) {
    Gallery* gallery = context;
    view_dispatcher_send_custom_event(gallery->view_dispatcher, GalleryEventShowMenu);
}

static void gallery_text_callback(void* context) {
    Gallery* gallery = context;
    view_dispatcher_send_custom_event(gallery->view_dispatcher, GalleryEventTextEntered);
}

static void gallery_level_changed(VariableItem* item) {
    variable_item_set_current_value_text(item, gallery_levels[variable_item_get_current_value_index(item)]);
}

static void gallery_level_text(VariableItem* item, uint8_t index, FuriString* text) {
    UNUSED(item);
    furi_string_set(text, gallery_levels[index]);
}

static bool gallery_custom_event(void* context, uint32_t event) {
    Gallery* gallery = context;
    if(event == GalleryEventShowMenu) {
        view_dispatcher_switch_to_view(gallery->view_dispatcher, GalleryViewMenu);
        return true;
    }
    if(event == GalleryEventTextEntered) {
        furi_string_printf(gallery->text, "You entered:\n%s", gallery->name);
        text_box_set_text(gallery->text_box, furi_string_get_cstr(gallery->text));
        view_dispatcher_switch_to_view(gallery->view_dispatcher, GalleryViewTextBox);
        return true;
    }
    return false;
}

int32_t view_gallery_app(void* p) {
    UNUSED(p);
    Gallery* gallery = calloc(1, sizeof(Gallery));
    furi_check(gallery);
    Gui* gui = furi_record_open(RECORD_GUI);
    gallery->text = furi_string_alloc();
    strlcpy(gallery->name, "fox", sizeof(gallery->name));

    gallery->view_dispatcher = view_dispatcher_alloc();
    view_dispatcher_set_event_callback_context(gallery->view_dispatcher, gallery);
    view_dispatcher_set_custom_event_callback(gallery->view_dispatcher, gallery_custom_event);

    gallery->submenu = submenu_alloc();
    submenu_set_header(gallery->submenu, "View Gallery");
    submenu_add_item(gallery->submenu, "Dialog", GalleryViewDialog, gallery_menu_callback, gallery);
    submenu_add_item(gallery->submenu, "Popup", GalleryViewPopup, gallery_menu_callback, gallery);
    submenu_add_item(gallery->submenu, "Text input", GalleryViewTextInput, gallery_menu_callback, gallery);
    submenu_add_item(gallery->submenu, "Variable list", GalleryViewList, gallery_menu_callback, gallery);
    submenu_add_item(gallery->submenu, "Text box", GalleryViewTextBox, gallery_menu_callback, gallery);
    submenu_add_item(gallery->submenu, "Loading", GalleryViewLoading, gallery_menu_callback, gallery);
    view_set_previous_callback(submenu_get_view(gallery->submenu), gallery_exit);

    gallery->dialog_ex = dialog_ex_alloc();
    dialog_ex_set_header(gallery->dialog_ex, "Dialog");
    dialog_ex_set_text(gallery->dialog_ex, "Three buttons. Each press is reported back.");
    dialog_ex_set_left_button_text(gallery->dialog_ex, "Left");
    dialog_ex_set_center_button_text(gallery->dialog_ex, "Center");
    dialog_ex_set_right_button_text(gallery->dialog_ex, "Right");
    dialog_ex_set_result_callback(gallery->dialog_ex, gallery_dialog_callback);
    dialog_ex_set_context(gallery->dialog_ex, gallery);
    view_set_previous_callback(dialog_ex_get_view(gallery->dialog_ex), gallery_back_to_menu);

    gallery->popup = popup_alloc();
    popup_set_header(gallery->popup, "Popup");
    popup_set_text(gallery->popup, "Closes by itself after 3 seconds, or on OK.");
    popup_set_icon(gallery->popup, PopupIconOk);
    popup_set_timeout(gallery->popup, 3000);
    popup_enable_timeout(gallery->popup);
    popup_set_callback(gallery->popup, gallery_popup_callback);
    popup_set_context(gallery->popup, gallery);
    view_set_previous_callback(popup_get_view(gallery->popup), gallery_back_to_menu);

    gallery->text_input = text_input_alloc();
    text_input_set_header_text(gallery->text_input, "Enter a name");
    text_input_set_result_callback(
        gallery->text_input, gallery_text_callback, gallery, gallery->name, sizeof(gallery->name), false);
    view_set_previous_callback(text_input_get_view(gallery->text_input), gallery_back_to_menu);

    gallery->list = variable_item_list_alloc();
    variable_item_list_set_header(gallery->list, "Variable list");
    VariableItem* level = variable_item_list_add(gallery->list, "Level", COUNT_OF(gallery_levels), gallery_level_changed, gallery);
    variable_item_set_current_value_index(level, 1);
    variable_item_set_current_value_text(level, gallery_levels[1]);
    variable_item_set_values_text_callback(level, gallery_level_text);
    VariableItem* fixed = variable_item_list_add(gallery->list, "Read-only", 1, NULL, gallery);
    variable_item_set_current_value_text(fixed, "42");
    view_set_previous_callback(variable_item_list_get_view(gallery->list), gallery_back_to_menu);

    gallery->text_box = text_box_alloc();
    text_box_set_header(gallery->text_box, "Text box");
    text_box_set_text(gallery->text_box, "Plain text.\nSecond line, with \"quotes\" and a \\ backslash.");
    view_set_previous_callback(text_box_get_view(gallery->text_box), gallery_back_to_menu);

    gallery->loading = loading_alloc();
    loading_set_text(gallery->loading, "Working. Back returns to the menu.");
    view_set_previous_callback(loading_get_view(gallery->loading), gallery_back_to_menu);

    view_dispatcher_add_view(gallery->view_dispatcher, GalleryViewMenu, submenu_get_view(gallery->submenu));
    view_dispatcher_add_view(gallery->view_dispatcher, GalleryViewDialog, dialog_ex_get_view(gallery->dialog_ex));
    view_dispatcher_add_view(gallery->view_dispatcher, GalleryViewPopup, popup_get_view(gallery->popup));
    view_dispatcher_add_view(gallery->view_dispatcher, GalleryViewTextInput, text_input_get_view(gallery->text_input));
    view_dispatcher_add_view(gallery->view_dispatcher, GalleryViewList, variable_item_list_get_view(gallery->list));
    view_dispatcher_add_view(gallery->view_dispatcher, GalleryViewTextBox, text_box_get_view(gallery->text_box));
    view_dispatcher_add_view(gallery->view_dispatcher, GalleryViewLoading, loading_get_view(gallery->loading));
    view_dispatcher_attach_to_gui(gallery->view_dispatcher, gui, ViewDispatcherTypeFullscreen);
    view_dispatcher_switch_to_view(gallery->view_dispatcher, GalleryViewMenu);
    view_dispatcher_run(gallery->view_dispatcher);

    for(uint32_t view = GalleryViewMenu; view <= GalleryViewLoading; view++) {
        view_dispatcher_remove_view(gallery->view_dispatcher, view);
    }
    submenu_free(gallery->submenu);
    dialog_ex_free(gallery->dialog_ex);
    popup_free(gallery->popup);
    text_input_free(gallery->text_input);
    variable_item_list_free(gallery->list);
    text_box_free(gallery->text_box);
    loading_free(gallery->loading);
    view_dispatcher_free(gallery->view_dispatcher);
    furi_string_free(gallery->text);
    furi_record_close(RECORD_GUI);
    free(gallery);
    return 0;
}
