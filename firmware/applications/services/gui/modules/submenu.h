#pragma once

#include <gui/view.h>

#ifdef __cplusplus
extern "C" {
#endif

/** A list of choices. The phone shows it as numbered rows. */
typedef struct Submenu Submenu;

typedef void (*SubmenuItemCallback)(void* context, uint32_t index);

Submenu* submenu_alloc(void);
void submenu_free(Submenu* submenu);
View* submenu_get_view(Submenu* submenu);

/** `index` is the application's own id for the item; it is passed back to `callback`. */
void submenu_add_item(Submenu* submenu, const char* label, uint32_t index, SubmenuItemCallback callback, void* callback_context);

/** Remove all items and the header. */
void submenu_reset(Submenu* submenu);

void submenu_set_selected_item(Submenu* submenu, uint32_t index);
void submenu_set_header(Submenu* submenu, const char* header);

#ifdef __cplusplus
}
#endif
