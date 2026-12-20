#pragma once

#include <gui/view.h>

#ifdef __cplusplus
extern "C" {
#endif

/** A list of settings: each row has a label and a value picked from a few choices. */
typedef struct VariableItemList VariableItemList;
typedef struct VariableItem VariableItem;

/** The user picked another value for `item`. Set its new text here. */
typedef void (*VariableItemChangeCallback)(VariableItem* item);

/** Writes the text of value `index` of `item` into `text`. */
typedef void (*VariableItemValueTextCallback)(VariableItem* item, uint8_t index, FuriString* text);

/** A row was tapped. `index` is its position in the list. */
typedef void (*VariableItemListEnterCallback)(void* context, uint32_t index);

VariableItemList* variable_item_list_alloc(void);
void variable_item_list_free(VariableItemList* variable_item_list);
View* variable_item_list_get_view(VariableItemList* variable_item_list);
void variable_item_list_reset(VariableItemList* variable_item_list);

/** Extension over Flipper: a title for the list. */
void variable_item_list_set_header(VariableItemList* variable_item_list, const char* header);

/** A row with `values_count` choices. One choice makes the row read-only. */
VariableItem* variable_item_list_add(
    VariableItemList* variable_item_list,
    const char* label,
    uint8_t values_count,
    VariableItemChangeCallback change_callback,
    void* context);

void variable_item_list_set_enter_callback(
    VariableItemList* variable_item_list,
    VariableItemListEnterCallback callback,
    void* context);

void variable_item_set_current_value_index(VariableItem* item, uint8_t current_value_index);
void variable_item_set_current_value_text(VariableItem* item, const char* current_value_text);
uint8_t variable_item_get_current_value_index(VariableItem* item);

/**
 * Extension over Flipper: name every value of a row up front. The phone then
 * offers them all in one list, and a choice is one step instead of a walk
 * through the values in between. For rows of up to VARIABLE_ITEM_VALUES_MAX
 * values; the change callback is still called and still sets the shown text.
 */
#define VARIABLE_ITEM_VALUES_MAX 32
void variable_item_set_values_text_callback(VariableItem* item, VariableItemValueTextCallback callback);
void* variable_item_get_context(VariableItem* item);

#ifdef __cplusplus
}
#endif
