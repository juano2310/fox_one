#include "nfc_i.h"

static bool nfc_custom_event_callback(void* context, uint32_t event) {
    Nfc* nfc = context;
    return scene_manager_handle_custom_event(nfc->scene_manager, event);
}

static bool nfc_back_event_callback(void* context) {
    Nfc* nfc = context;
    return scene_manager_handle_back_event(nfc->scene_manager);
}

static int32_t nfc_worker_thread(void* context) {
    Nfc* nfc = context;
    if(!furi_hal_nfc_start()) {
        view_dispatcher_send_custom_event(nfc->view_dispatcher, NfcCustomEventReaderFailed);
        return 0;
    }
    while(!nfc->worker_stop) {
        if(furi_hal_nfc_poll_a(&nfc->target, 300)) {
            view_dispatcher_send_custom_event(nfc->view_dispatcher, NfcCustomEventCardFound);
            break;
        }
    }
    furi_hal_nfc_stop();
    return 0;
}

void nfc_worker_start(Nfc* nfc) {
    furi_check(nfc->worker == NULL);
    nfc->worker_stop = false;
    nfc->worker = furi_thread_alloc_ex("NfcWorker", 4096, nfc_worker_thread, nfc);
    furi_thread_start(nfc->worker);
}

void nfc_worker_stop(Nfc* nfc) {
    if(!nfc->worker) {
        return;
    }
    nfc->worker_stop = true;
    furi_thread_join(nfc->worker);
    furi_thread_free(nfc->worker);
    nfc->worker = NULL;
}

static Nfc* nfc_alloc(void) {
    Nfc* nfc = calloc(1, sizeof(Nfc));
    furi_check(nfc);
    nfc->text = furi_string_alloc();
    nfc->gui = furi_record_open(RECORD_GUI);
    nfc->notifications = furi_record_open(RECORD_NOTIFICATION);

    nfc->view_dispatcher = view_dispatcher_alloc();
    nfc->scene_manager = scene_manager_alloc(&nfc_scene_handlers, nfc);
    view_dispatcher_set_event_callback_context(nfc->view_dispatcher, nfc);
    view_dispatcher_set_custom_event_callback(nfc->view_dispatcher, nfc_custom_event_callback);
    view_dispatcher_set_navigation_event_callback(nfc->view_dispatcher, nfc_back_event_callback);

    nfc->submenu = submenu_alloc();
    view_dispatcher_add_view(nfc->view_dispatcher, NfcViewSubmenu, submenu_get_view(nfc->submenu));
    nfc->loading = loading_alloc();
    view_dispatcher_add_view(nfc->view_dispatcher, NfcViewLoading, loading_get_view(nfc->loading));
    nfc->popup = popup_alloc();
    view_dispatcher_add_view(nfc->view_dispatcher, NfcViewPopup, popup_get_view(nfc->popup));
    nfc->dialog_ex = dialog_ex_alloc();
    view_dispatcher_add_view(nfc->view_dispatcher, NfcViewDialogEx, dialog_ex_get_view(nfc->dialog_ex));

    view_dispatcher_attach_to_gui(nfc->view_dispatcher, nfc->gui, ViewDispatcherTypeFullscreen);
    return nfc;
}

static void nfc_free(Nfc* nfc) {
    scene_manager_stop(nfc->scene_manager);
    nfc_worker_stop(nfc);

    view_dispatcher_remove_view(nfc->view_dispatcher, NfcViewSubmenu);
    submenu_free(nfc->submenu);
    view_dispatcher_remove_view(nfc->view_dispatcher, NfcViewLoading);
    loading_free(nfc->loading);
    view_dispatcher_remove_view(nfc->view_dispatcher, NfcViewPopup);
    popup_free(nfc->popup);
    view_dispatcher_remove_view(nfc->view_dispatcher, NfcViewDialogEx);
    dialog_ex_free(nfc->dialog_ex);

    scene_manager_free(nfc->scene_manager);
    view_dispatcher_free(nfc->view_dispatcher);
    furi_record_close(RECORD_NOTIFICATION);
    furi_record_close(RECORD_GUI);
    furi_string_free(nfc->text);
    free(nfc);
}

int32_t nfc_app(void* p) {
    UNUSED(p);
    Nfc* nfc = nfc_alloc();
    scene_manager_next_scene(nfc->scene_manager, NfcSceneStart);
    view_dispatcher_run(nfc->view_dispatcher);
    nfc_free(nfc);
    return 0;
}
