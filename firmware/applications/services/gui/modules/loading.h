#pragma once

#include <gui/view.h>

#ifdef __cplusplus
extern "C" {
#endif

/** "Working on it": shown while the device waits for something. */
typedef struct Loading Loading;

Loading* loading_alloc(void);
void loading_free(Loading* loading);
View* loading_get_view(Loading* loading);

/** Extension over Flipper: say what is being waited for. */
void loading_set_text(Loading* loading, const char* text);

#ifdef __cplusplus
}
#endif
