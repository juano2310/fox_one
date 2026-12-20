#pragma once

#include <gui/view.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Read-only text, scrolled on the phone. */
typedef struct TextBox TextBox;

TextBox* text_box_alloc(void);
void text_box_free(TextBox* text_box);
View* text_box_get_view(TextBox* text_box);
void text_box_reset(TextBox* text_box);

/** The text is copied. */
void text_box_set_text(TextBox* text_box, const char* text);

/** Extension over Flipper: a title above the text. */
void text_box_set_header(TextBox* text_box, const char* header);

#ifdef __cplusplus
}
#endif
