#include "text_box.h"

struct TextBox {
    View* view;
    FuriString* header;
    FuriString* text;
};

static void text_box_serialize(JsonWriter* json, void* context) {
    TextBox* text_box = context;
    json_object_begin(json);
    json_kv_string(json, "type", "text_box");
    json_kv_string(json, "header", furi_string_get_cstr(text_box->header));
    json_kv_string(json, "text", furi_string_get_cstr(text_box->text));
    json_object_end(json);
}

TextBox* text_box_alloc(void) {
    TextBox* text_box = calloc(1, sizeof(TextBox));
    furi_check(text_box);
    text_box->header = furi_string_alloc();
    text_box->text = furi_string_alloc();
    text_box->view = view_alloc();
    view_set_context(text_box->view, text_box);
    view_set_serialize_callback(text_box->view, text_box_serialize);
    return text_box;
}

void text_box_free(TextBox* text_box) {
    furi_check(text_box);
    furi_string_free(text_box->header);
    furi_string_free(text_box->text);
    view_free(text_box->view);
    free(text_box);
}

View* text_box_get_view(TextBox* text_box) {
    furi_check(text_box);
    return text_box->view;
}

void text_box_reset(TextBox* text_box) {
    furi_check(text_box);
    furi_string_reset(text_box->header);
    furi_string_reset(text_box->text);
    view_commit(text_box->view);
}

void text_box_set_text(TextBox* text_box, const char* text) {
    furi_check(text_box);
    furi_string_set(text_box->text, text);
    view_commit(text_box->view);
}

void text_box_set_header(TextBox* text_box, const char* header) {
    furi_check(text_box);
    furi_string_set(text_box->header, header);
    view_commit(text_box->view);
}
