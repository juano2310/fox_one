#pragma once

#include <gui/view.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Ask for a line of text. The phone uses its own keyboard. */
typedef struct TextInput TextInput;

typedef void (*TextInputCallback)(void* context);

TextInput* text_input_alloc(void);
void text_input_free(TextInput* text_input);
View* text_input_get_view(TextInput* text_input);

void text_input_set_header_text(TextInput* text_input, const char* text);

/**
 * `text_buffer` holds the default text and receives the result
 * (NUL-terminated, at most `text_buffer_size - 1` bytes) before `callback`
 * runs. With `clear_default_text` the phone starts with an empty field.
 */
void text_input_set_result_callback(
    TextInput* text_input,
    TextInputCallback callback,
    void* callback_context,
    char* text_buffer,
    size_t text_buffer_size,
    bool clear_default_text);

void text_input_reset(TextInput* text_input);

#ifdef __cplusplus
}
#endif
