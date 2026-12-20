#pragma once

#include <gui/view.h>

#ifdef __cplusplus
extern "C" {
#endif

/** A short result message that goes away on a tap or after a timeout. */
typedef struct Popup Popup;

typedef enum {
    PopupIconInfo,
    PopupIconOk,
    PopupIconError,
} PopupIcon;

/** May run in the timer task (on timeout): only queue an event from here. */
typedef void (*PopupCallback)(void* context);

Popup* popup_alloc(void);
void popup_free(Popup* popup);
View* popup_get_view(Popup* popup);

void popup_set_callback(Popup* popup, PopupCallback callback);
void popup_set_context(Popup* popup, void* context);
void popup_set_header(Popup* popup, const char* text);
void popup_set_text(Popup* popup, const char* text);
void popup_set_icon(Popup* popup, PopupIcon icon);

/** Timeout in milliseconds, used only when enabled. */
void popup_set_timeout(Popup* popup, uint32_t timeout_in_ms);
void popup_enable_timeout(Popup* popup);
void popup_disable_timeout(Popup* popup);

void popup_reset(Popup* popup);

#ifdef __cplusplus
}
#endif
