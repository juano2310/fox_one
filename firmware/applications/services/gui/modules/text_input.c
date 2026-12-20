#include "text_input.h"

#include <string.h>

struct TextInput {
    View* view;
    FuriString* header;
    TextInputCallback callback;
    void* callback_context;
    char* text_buffer;
    size_t text_buffer_size;
    bool clear_default_text;
};

static void text_input_serialize(JsonWriter* json, void* context) {
    TextInput* text_input = context;
    const bool has_default = text_input->text_buffer && !text_input->clear_default_text;
    json_object_begin(json);
    json_kv_string(json, "type", "text_input");
    json_kv_string(json, "header", furi_string_get_cstr(text_input->header));
    json_kv_string(json, "text", has_default ? text_input->text_buffer : "");
    json_kv_int(json, "max", text_input->text_buffer_size > 0 ? (int32_t)(text_input->text_buffer_size - 1) : 0);
    json_object_end(json);
}

/* Copy as much of `source` as fits without cutting a UTF-8 character in half. */
static void text_input_copy(char* target, size_t target_size, const char* source) {
    size_t length = strlen(source);
    if(length >= target_size) {
        length = target_size - 1;
        while(length > 0 && ((unsigned char)source[length] & 0xC0) == 0x80) {
            length--;
        }
    }
    memcpy(target, source, length);
    target[length] = '\0';
}

static bool text_input_event(const GuiRemoteEvent* event, void* context) {
    TextInput* text_input = context;
    if(event->type != GuiRemoteEventText || !text_input->text_buffer || text_input->text_buffer_size == 0) {
        return false;
    }
    text_input_copy(text_input->text_buffer, text_input->text_buffer_size, event->text);
    if(text_input->callback) {
        text_input->callback(text_input->callback_context);
    }
    return true;
}

TextInput* text_input_alloc(void) {
    TextInput* text_input = calloc(1, sizeof(TextInput));
    furi_check(text_input);
    text_input->header = furi_string_alloc();
    text_input->view = view_alloc();
    view_set_context(text_input->view, text_input);
    view_set_serialize_callback(text_input->view, text_input_serialize);
    view_set_event_callback(text_input->view, text_input_event);
    return text_input;
}

void text_input_free(TextInput* text_input) {
    furi_check(text_input);
    furi_string_free(text_input->header);
    view_free(text_input->view);
    free(text_input);
}

View* text_input_get_view(TextInput* text_input) {
    furi_check(text_input);
    return text_input->view;
}

void text_input_set_header_text(TextInput* text_input, const char* text) {
    furi_check(text_input);
    furi_string_set(text_input->header, text);
    view_commit(text_input->view);
}

void text_input_set_result_callback(
    TextInput* text_input,
    TextInputCallback callback,
    void* callback_context,
    char* text_buffer,
    size_t text_buffer_size,
    bool clear_default_text) {
    furi_check(text_input);
    text_input->callback = callback;
    text_input->callback_context = callback_context;
    text_input->text_buffer = text_buffer;
    text_input->text_buffer_size = text_buffer_size;
    text_input->clear_default_text = clear_default_text;
    view_commit(text_input->view);
}

void text_input_reset(TextInput* text_input) {
    furi_check(text_input);
    furi_string_reset(text_input->header);
    text_input->callback = NULL;
    text_input->callback_context = NULL;
    text_input->text_buffer = NULL;
    text_input->text_buffer_size = 0;
    text_input->clear_default_text = false;
    view_commit(text_input->view);
}
