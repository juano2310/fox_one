#pragma once

#include <furi.h>
#include <furi_hal.h>
#include <gui/gui.h>
#include <gui/modules/dialog_ex.h>
#include <gui/modules/loading.h>
#include <gui/modules/popup.h>
#include <gui/modules/submenu.h>
#include <gui/scene_manager.h>
#include <gui/view_dispatcher.h>
#include <notification/notification.h>

#include "scenes/nfc_scene.h"

typedef enum {
    NfcViewSubmenu,
    NfcViewLoading,
    NfcViewPopup,
    NfcViewDialogEx,
} NfcView;

typedef enum {
    /* Low values are submenu indexes; scene-specific events start here. */
    NfcCustomEventCardFound = 100,
    NfcCustomEventReaderFailed,
    NfcCustomEventViewDone,
} NfcCustomEvent;

typedef struct {
    Gui* gui;
    NotificationApp* notifications;
    ViewDispatcher* view_dispatcher;
    SceneManager* scene_manager;

    Submenu* submenu;
    Loading* loading;
    Popup* popup;
    DialogEx* dialog_ex;

    FuriString* text;

    /* The card poller runs in its own thread so the scene stays responsive. */
    FuriThread* worker;
    volatile bool worker_stop;
    FuriHalNfcTargetA target;
} Nfc;

/** Start looking for a card. Sends NfcCustomEventCardFound or NfcCustomEventReaderFailed. */
void nfc_worker_start(Nfc* nfc);

/** Stop the poller and power the reader down. Safe to call when it is not running. */
void nfc_worker_stop(Nfc* nfc);
