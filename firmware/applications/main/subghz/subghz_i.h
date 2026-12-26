#pragma once

#include <stdio.h>
#include <string.h>

#include <furi.h>
#include <furi_hal.h>
#include <gui/gui.h>
#include <gui/modules/dialog_ex.h>
#include <gui/modules/loading.h>
#include <gui/modules/popup.h>
#include <gui/modules/submenu.h>
#include <gui/modules/text_box.h>
#include <gui/modules/text_input.h>
#include <gui/modules/variable_item_list.h>
#include <gui/scene_manager.h>
#include <gui/view_dispatcher.h>
#include <notification/notification.h>
#include <storage/storage.h>
#include <subghz/devices/cc1101_configs.h>
#include <subghz/subghz_key.h>

#include "scenes/subghz_scene.h"

#define SUBGHZ_FOLDER "subghz"
#define SUBGHZ_EXTENSION ".sub"
#define SUBGHZ_SAVED_MAX 32
#define SUBGHZ_TICK_MS 100
#define SUBGHZ_TX_REPEAT 10

typedef enum {
    SubGhzViewSubmenu,
    SubGhzViewVariableItemList,
    SubGhzViewTextBox,
    SubGhzViewDialogEx,
    SubGhzViewTextInput,
    SubGhzViewPopup,
    SubGhzViewLoading,
} SubGhzView;

typedef enum {
    /* Low values are submenu indexes; scene-specific events start here. */
    SubGhzCustomEventDialogLeft = 100,
    SubGhzCustomEventDialogCenter,
    SubGhzCustomEventDialogRight,
    SubGhzCustomEventTextDone,
    SubGhzCustomEventPopupDone,
} SubGhzCustomEvent;

typedef struct {
    Gui* gui;
    NotificationApp* notifications;
    ViewDispatcher* view_dispatcher;
    SceneManager* scene_manager;
    Submenu* submenu;
    VariableItemList* variable_item_list;
    TextBox* text_box;
    DialogEx* dialog_ex;
    TextInput* text_input;
    Popup* popup;
    Loading* loading;
    FuriString* text;
    VariableItem* rssi_item;
    uint8_t frequency_index;
    uint32_t ticks;

    /* The key in hand: just received, or loaded from a file. */
    SubGhzKey key;
    bool key_from_file;
    char name[STORAGE_NAME_MAX + 1];
    SubGhzPrincetonDecoder decoder;

    /* What the "done" scene shows, and where it goes back to. */
    bool done_ok;
    uint32_t done_return_scene;

    char saved[SUBGHZ_SAVED_MAX][STORAGE_NAME_MAX + 1];
    size_t saved_count;
} SubGhz;

/* The frequencies the app offers. */
#define SUBGHZ_FREQUENCY_COUNT 4
extern const uint32_t subghz_frequencies[SUBGHZ_FREQUENCY_COUNT];

void subghz_format_frequency(FuriString* out, uint32_t hz);
/* Names the values of a Frequency row (variable_item_set_values_text_callback). */
void subghz_frequency_text(VariableItem* item, uint8_t index, FuriString* text);
/* Sends DialogLeft/Center/Right as custom events; context is the SubGhz. */
void subghz_dialog_callback(DialogExResult result, void* context);
/* Show a short message, then return to `return_scene`. */
void subghz_show_done(SubGhz* subghz, bool ok, const char* message, uint32_t return_scene);
