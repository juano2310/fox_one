#include "variable_item_list.h"

#include <string.h>

#define VARIABLE_ITEM_LIST_MAX 16

struct VariableItem {
    VariableItemList* list;
    FuriString* label;
    FuriString* value_text;
    uint8_t values_count;
    uint8_t current_value_index;
    VariableItemChangeCallback change_callback;
    VariableItemValueTextCallback values_callback;
    void* context;
};

struct VariableItemList {
    View* view;
    FuriString* header;
    VariableItem items[VARIABLE_ITEM_LIST_MAX];
    size_t count;
    VariableItemListEnterCallback enter_callback;
    void* enter_context;
    FuriString* scratch; /* value texts while serializing */
};

static void variable_item_list_serialize(JsonWriter* json, void* context) {
    VariableItemList* list = context;
    json_object_begin(json);
    json_kv_string(json, "type", "var_list");
    json_kv_string(json, "header", furi_string_get_cstr(list->header));
    json_key(json, "items");
    json_array_begin(json);
    for(size_t i = 0; i < list->count; i++) {
        const VariableItem* item = &list->items[i];
        json_object_begin(json);
        json_kv_string(json, "l", furi_string_get_cstr(item->label));
        json_kv_string(json, "v", furi_string_get_cstr(item->value_text));
        json_kv_int(json, "n", item->values_count);
        json_kv_int(json, "c", item->current_value_index);
        if(item->values_callback && item->values_count > 1 && item->values_count <= VARIABLE_ITEM_VALUES_MAX) {
            json_key(json, "vals");
            json_array_begin(json);
            for(uint8_t value = 0; value < item->values_count; value++) {
                furi_string_reset(list->scratch);
                item->values_callback((VariableItem*)item, value, list->scratch);
                json_string(json, furi_string_get_cstr(list->scratch));
            }
            json_array_end(json);
        }
        json_object_end(json);
    }
    json_array_end(json);
    json_kv_int(json, "sel", 0);
    json_object_end(json);
}

static bool variable_item_list_event(const GuiRemoteEvent* event, void* context) {
    VariableItemList* list = context;
    if(event->index < 0 || (size_t)event->index >= list->count) {
        return false;
    }
    VariableItem* item = &list->items[event->index];
    if(event->type == GuiRemoteEventChange) {
        if(event->choice < 0 || event->choice >= item->values_count) {
            return false;
        }
        item->current_value_index = (uint8_t)event->choice;
        if(item->change_callback) {
            item->change_callback(item);
        }
        view_commit(list->view);
        return true;
    }
    if(event->type == GuiRemoteEventSelect) {
        if(list->enter_callback) {
            list->enter_callback(list->enter_context, (uint32_t)event->index);
        }
        return true;
    }
    return false;
}

VariableItemList* variable_item_list_alloc(void) {
    VariableItemList* list = calloc(1, sizeof(VariableItemList));
    furi_check(list);
    list->header = furi_string_alloc();
    list->scratch = furi_string_alloc();
    list->view = view_alloc();
    view_set_context(list->view, list);
    view_set_serialize_callback(list->view, variable_item_list_serialize);
    view_set_event_callback(list->view, variable_item_list_event);
    return list;
}

void variable_item_list_free(VariableItemList* list) {
    furi_check(list);
    variable_item_list_reset(list);
    furi_string_free(list->header);
    furi_string_free(list->scratch);
    view_free(list->view);
    free(list);
}

View* variable_item_list_get_view(VariableItemList* list) {
    furi_check(list);
    return list->view;
}

void variable_item_list_reset(VariableItemList* list) {
    furi_check(list);
    for(size_t i = 0; i < list->count; i++) {
        furi_string_free(list->items[i].label);
        furi_string_free(list->items[i].value_text);
    }
    list->count = 0;
    list->enter_callback = NULL;
    list->enter_context = NULL;
    furi_string_reset(list->header);
    view_commit(list->view);
}

void variable_item_list_set_header(VariableItemList* list, const char* header) {
    furi_check(list);
    furi_string_set(list->header, header);
    view_commit(list->view);
}

VariableItem* variable_item_list_add(
    VariableItemList* list,
    const char* label,
    uint8_t values_count,
    VariableItemChangeCallback change_callback,
    void* context) {
    furi_check(list && label);
    furi_check(list->count < VARIABLE_ITEM_LIST_MAX);
    VariableItem* item = &list->items[list->count++];
    item->list = list;
    item->label = furi_string_alloc_set(label);
    item->value_text = furi_string_alloc();
    item->values_count = values_count ? values_count : 1;
    item->current_value_index = 0;
    item->change_callback = change_callback;
    item->values_callback = NULL;
    item->context = context;
    view_commit(list->view);
    return item;
}

void variable_item_list_set_enter_callback(VariableItemList* list, VariableItemListEnterCallback callback, void* context) {
    furi_check(list);
    list->enter_callback = callback;
    list->enter_context = context;
}

void variable_item_set_current_value_index(VariableItem* item, uint8_t current_value_index) {
    furi_check(item);
    item->current_value_index = current_value_index;
    view_commit(item->list->view);
}

void variable_item_set_current_value_text(VariableItem* item, const char* current_value_text) {
    furi_check(item);
    furi_string_set(item->value_text, current_value_text);
    view_commit(item->list->view);
}

uint8_t variable_item_get_current_value_index(VariableItem* item) {
    furi_check(item);
    return item->current_value_index;
}

void variable_item_set_values_text_callback(VariableItem* item, VariableItemValueTextCallback callback) {
    furi_check(item);
    item->values_callback = callback;
    view_commit(item->list->view);
}

void* variable_item_get_context(VariableItem* item) {
    furi_check(item);
    return item->context;
}
