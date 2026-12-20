#pragma once

#include <gui/view.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * A message with up to three buttons. Flipper's version also takes pixel
 * positions and an icon for each element; a phone lays the text out itself,
 * so those arguments are gone.
 */
typedef struct DialogEx DialogEx;

typedef enum {
    DialogExResultLeft,
    DialogExResultCenter,
    DialogExResultRight,
} DialogExResult;

typedef void (*DialogExResultCallback)(DialogExResult result, void* context);

DialogEx* dialog_ex_alloc(void);
void dialog_ex_free(DialogEx* dialog_ex);
View* dialog_ex_get_view(DialogEx* dialog_ex);

void dialog_ex_set_result_callback(DialogEx* dialog_ex, DialogExResultCallback callback);
void dialog_ex_set_context(DialogEx* dialog_ex, void* context);

void dialog_ex_set_header(DialogEx* dialog_ex, const char* text);
void dialog_ex_set_text(DialogEx* dialog_ex, const char* text);

/** Pass NULL to hide a button. */
void dialog_ex_set_left_button_text(DialogEx* dialog_ex, const char* text);
void dialog_ex_set_center_button_text(DialogEx* dialog_ex, const char* text);
void dialog_ex_set_right_button_text(DialogEx* dialog_ex, const char* text);

/** Clear the texts, the buttons, the callback and the context. */
void dialog_ex_reset(DialogEx* dialog_ex);

#ifdef __cplusplus
}
#endif
