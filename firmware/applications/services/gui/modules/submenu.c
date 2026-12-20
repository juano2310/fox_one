#include "submenu.h"

#include <string.h>

typedef struct {
    char* label;
    uint32_t index;
    SubmenuItemCallback callback;
    void* callback_context;
} SubmenuItem;

struct Submenu {
    View* view;
    FuriString* header;
    SubmenuItem* items;
    size_t count;
    size_t capacity;
    uint32_t selected;
};

static void submenu_serialize(JsonWriter* json, void* context) {
    Submenu* submenu = context;
    json_object_begin(json);
    json_kv_string(json, "type", "submenu");
    json_kv_string(json, "header", furi_string_get_cstr(submenu->header));
    json_key(json, "items");
    json_array_begin(json);
    for(size_t i = 0; i < submenu->count; i++) {
        json_object_begin(json);
        json_kv_string(json, "l", submenu->items[i].label);
        json_kv_int(json, "i", (int32_t)submenu->items[i].index);
        json_object_end(json);
    }
    json_array_end(json);
    json_kv_int(json, "sel", (int32_t)submenu->selected);
    json_object_end(json);
}

static bool submenu_event(const GuiRemoteEvent* event, void* context) {
    Submenu* submenu = context;
    if(event->type != GuiRemoteEventSelect) {
        return false;
    }
    for(size_t i = 0; i < submenu->count; i++) {
        SubmenuItem* item = &submenu->items[i];
        if(item->index == (uint32_t)event->index) {
            submenu->selected = item->index;
            if(item->callback) {
                item->callback(item->callback_context, item->index);
            }
            return true;
        }
    }
    return false;
}

Submenu* submenu_alloc(void) {
    Submenu* submenu = calloc(1, sizeof(Submenu));
    furi_check(submenu);
    submenu->header = furi_string_alloc();
    submenu->view = view_alloc();
    view_set_context(submenu->view, submenu);
    view_set_serialize_callback(submenu->view, submenu_serialize);
    view_set_event_callback(submenu->view, submenu_event);
    return submenu;
}

void submenu_free(Submenu* submenu) {
    furi_check(submenu);
    submenu_reset(submenu);
    free(submenu->items);
    furi_string_free(submenu->header);
    view_free(submenu->view);
    free(submenu);
}

View* submenu_get_view(Submenu* submenu) {
    furi_check(submenu);
    return submenu->view;
}

void submenu_add_item(Submenu* submenu, const char* label, uint32_t index, SubmenuItemCallback callback, void* callback_context) {
    furi_check(submenu && label);
    if(submenu->count == submenu->capacity) {
        const size_t capacity = submenu->capacity ? submenu->capacity * 2 : 8;
        SubmenuItem* items = realloc(submenu->items, capacity * sizeof(SubmenuItem));
        furi_check(items);
        submenu->items = items;
        submenu->capacity = capacity;
    }
    SubmenuItem* item = &submenu->items[submenu->count++];
    item->label = strdup(label);
    furi_check(item->label);
    item->index = index;
    item->callback = callback;
    item->callback_context = callback_context;
    view_commit(submenu->view);
}

void submenu_reset(Submenu* submenu) {
    furi_check(submenu);
    for(size_t i = 0; i < submenu->count; i++) {
        free(submenu->items[i].label);
    }
    submenu->count = 0;
    submenu->selected = 0;
    furi_string_reset(submenu->header);
    view_commit(submenu->view);
}

void submenu_set_selected_item(Submenu* submenu, uint32_t index) {
    furi_check(submenu);
    submenu->selected = index;
    view_commit(submenu->view);
}

void submenu_set_header(Submenu* submenu, const char* header) {
    furi_check(submenu);
    furi_string_set(submenu->header, header);
    view_commit(submenu->view);
}
