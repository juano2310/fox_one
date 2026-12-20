#include "dialog_ex.h"

struct DialogEx {
    View* view;
    FuriString* header;
    FuriString* text;
    FuriString* buttons[3]; /* indexed by DialogExResult */
    bool button_shown[3];
    DialogExResultCallback callback;
    void* context;
};

static const char* const dialog_ex_button_keys[3] = {"left", "center", "right"};

static void dialog_ex_serialize(JsonWriter* json, void* context) {
    DialogEx* dialog_ex = context;
    json_object_begin(json);
    json_kv_string(json, "type", "dialog");
    json_kv_string(json, "header", furi_string_get_cstr(dialog_ex->header));
    json_kv_string(json, "text", furi_string_get_cstr(dialog_ex->text));
    for(size_t i = 0; i < 3; i++) {
        if(dialog_ex->button_shown[i]) {
            json_kv_string(json, dialog_ex_button_keys[i], furi_string_get_cstr(dialog_ex->buttons[i]));
        }
    }
    json_object_end(json);
}

static bool dialog_ex_event(const GuiRemoteEvent* event, void* context) {
    DialogEx* dialog_ex = context;
    if(event->type != GuiRemoteEventButton) {
        return false;
    }
    const DialogExResult result = event->button == GuiButtonLeft  ? DialogExResultLeft :
                                  event->button == GuiButtonRight ? DialogExResultRight :
                                                                    DialogExResultCenter;
    if(!dialog_ex->button_shown[result]) {
        return false;
    }
    if(dialog_ex->callback) {
        dialog_ex->callback(result, dialog_ex->context);
    }
    return true;
}

DialogEx* dialog_ex_alloc(void) {
    DialogEx* dialog_ex = calloc(1, sizeof(DialogEx));
    furi_check(dialog_ex);
    dialog_ex->header = furi_string_alloc();
    dialog_ex->text = furi_string_alloc();
    for(size_t i = 0; i < 3; i++) {
        dialog_ex->buttons[i] = furi_string_alloc();
    }
    dialog_ex->view = view_alloc();
    view_set_context(dialog_ex->view, dialog_ex);
    view_set_serialize_callback(dialog_ex->view, dialog_ex_serialize);
    view_set_event_callback(dialog_ex->view, dialog_ex_event);
    return dialog_ex;
}

void dialog_ex_free(DialogEx* dialog_ex) {
    furi_check(dialog_ex);
    furi_string_free(dialog_ex->header);
    furi_string_free(dialog_ex->text);
    for(size_t i = 0; i < 3; i++) {
        furi_string_free(dialog_ex->buttons[i]);
    }
    view_free(dialog_ex->view);
    free(dialog_ex);
}

View* dialog_ex_get_view(DialogEx* dialog_ex) {
    furi_check(dialog_ex);
    return dialog_ex->view;
}

void dialog_ex_set_result_callback(DialogEx* dialog_ex, DialogExResultCallback callback) {
    furi_check(dialog_ex);
    dialog_ex->callback = callback;
}

void dialog_ex_set_context(DialogEx* dialog_ex, void* context) {
    furi_check(dialog_ex);
    dialog_ex->context = context;
}

void dialog_ex_set_header(DialogEx* dialog_ex, const char* text) {
    furi_check(dialog_ex);
    furi_string_set(dialog_ex->header, text);
    view_commit(dialog_ex->view);
}

void dialog_ex_set_text(DialogEx* dialog_ex, const char* text) {
    furi_check(dialog_ex);
    furi_string_set(dialog_ex->text, text);
    view_commit(dialog_ex->view);
}

static void dialog_ex_set_button(DialogEx* dialog_ex, DialogExResult button, const char* text) {
    furi_check(dialog_ex);
    dialog_ex->button_shown[button] = (text != NULL);
    furi_string_set(dialog_ex->buttons[button], text);
    view_commit(dialog_ex->view);
}

void dialog_ex_set_left_button_text(DialogEx* dialog_ex, const char* text) {
    dialog_ex_set_button(dialog_ex, DialogExResultLeft, text);
}

void dialog_ex_set_center_button_text(DialogEx* dialog_ex, const char* text) {
    dialog_ex_set_button(dialog_ex, DialogExResultCenter, text);
}

void dialog_ex_set_right_button_text(DialogEx* dialog_ex, const char* text) {
    dialog_ex_set_button(dialog_ex, DialogExResultRight, text);
}

void dialog_ex_reset(DialogEx* dialog_ex) {
    furi_check(dialog_ex);
    furi_string_reset(dialog_ex->header);
    furi_string_reset(dialog_ex->text);
    for(size_t i = 0; i < 3; i++) {
        furi_string_reset(dialog_ex->buttons[i]);
        dialog_ex->button_shown[i] = false;
    }
    dialog_ex->callback = NULL;
    dialog_ex->context = NULL;
    view_commit(dialog_ex->view);
}
