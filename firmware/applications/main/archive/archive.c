#include <dirent.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>

#include <furi.h>
#include <gui/gui.h>
#include <gui/modules/dialog_ex.h>
#include <gui/modules/submenu.h>
#include <gui/view_dispatcher.h>
#include <storage/storage.h>

/* Files: a browser for the microSD card. One submenu that is refilled as the
 * user walks the directory tree, and a dialog for file details. */

#define ARCHIVE_ENTRIES_MAX 48
#define ARCHIVE_NAME_MAX 64

typedef enum {
    ArchiveViewSubmenu,
    ArchiveViewDialogEx,
} ArchiveView;

typedef enum {
    /* Values below ARCHIVE_ENTRIES_MAX are entry indexes. */
    ArchiveCustomEventDialogDone = 1000,
} ArchiveCustomEvent;

typedef struct {
    char name[ARCHIVE_NAME_MAX];
    bool is_dir;
} ArchiveEntry;

typedef struct {
    Gui* gui;
    ViewDispatcher* view_dispatcher;
    Submenu* submenu;
    DialogEx* dialog_ex;
    FuriString* path; /* relative to the card: "/" or "/subghz/saved" */
    FuriString* text;
    ArchiveEntry entries[ARCHIVE_ENTRIES_MAX];
    size_t count;
    bool showing_dialog;
    bool sd_present;
} Archive;

static void archive_full_path(Archive* archive, const char* name, FuriString* out) {
    furi_string_printf(out, "%s%s", STORAGE_EXT_PATH_PREFIX, furi_string_get_cstr(archive->path));
    if(name) {
        if(furi_string_size(archive->path) > 1) {
            furi_string_push_back(out, '/');
        }
        furi_string_cat(out, name);
    }
}

static void archive_submenu_callback(void* context, uint32_t index) {
    Archive* archive = context;
    view_dispatcher_send_custom_event(archive->view_dispatcher, index);
}

static void archive_dialog_callback(DialogExResult result, void* context) {
    Archive* archive = context;
    UNUSED(result);
    view_dispatcher_send_custom_event(archive->view_dispatcher, ArchiveCustomEventDialogDone);
}

static void archive_show_message(Archive* archive, const char* header, const char* text) {
    dialog_ex_reset(archive->dialog_ex);
    dialog_ex_set_header(archive->dialog_ex, header);
    dialog_ex_set_text(archive->dialog_ex, text);
    dialog_ex_set_center_button_text(archive->dialog_ex, "OK");
    dialog_ex_set_result_callback(archive->dialog_ex, archive_dialog_callback);
    dialog_ex_set_context(archive->dialog_ex, archive);
    archive->showing_dialog = true;
    view_dispatcher_switch_to_view(archive->view_dispatcher, ArchiveViewDialogEx);
}

/* Reads the current directory into the submenu. */
static void archive_show_directory(Archive* archive) {
    archive->count = 0;
    archive->showing_dialog = false;
    submenu_reset(archive->submenu);
    furi_string_printf(archive->text, "%s%s", STORAGE_EXT_PATH_PREFIX, furi_string_get_cstr(archive->path));
    submenu_set_header(archive->submenu, furi_string_get_cstr(archive->text));

    archive_full_path(archive, NULL, archive->text);
    DIR* dir = archive->sd_present ? opendir(furi_string_get_cstr(archive->text)) : NULL;
    if(dir) {
        struct dirent* item;
        while(archive->count < ARCHIVE_ENTRIES_MAX && (item = readdir(dir)) != NULL) {
            if(strcmp(item->d_name, ".") == 0 || strcmp(item->d_name, "..") == 0) {
                continue; /* FAT does not list these, other file systems do */
            }
            ArchiveEntry* entry = &archive->entries[archive->count];
            strlcpy(entry->name, item->d_name, sizeof(entry->name));
            entry->is_dir = item->d_type == DT_DIR;
            furi_string_printf(archive->text, "%s%s", entry->name, entry->is_dir ? "/" : "");
            submenu_add_item(
                archive->submenu,
                furi_string_get_cstr(archive->text),
                (uint32_t)archive->count,
                archive_submenu_callback,
                archive);
            archive->count++;
        }
        closedir(dir);
    }
    view_dispatcher_switch_to_view(archive->view_dispatcher, ArchiveViewSubmenu);

    if(!archive->sd_present) {
        archive_show_message(archive, "No SD card", "Insert a FAT-formatted microSD card and restart the device.");
    } else if(!dir) {
        archive_show_message(archive, "Cannot open", "This folder could not be read.");
    } else if(archive->count == 0) {
        archive_show_message(archive, "Empty", "Nothing saved here yet.");
    }
}

static void archive_open_entry(Archive* archive, size_t index) {
    const ArchiveEntry* entry = &archive->entries[index];
    if(entry->is_dir) {
        if(furi_string_size(archive->path) > 1) {
            furi_string_push_back(archive->path, '/');
        }
        furi_string_cat(archive->path, entry->name);
        archive_show_directory(archive);
        return;
    }
    struct stat info;
    archive_full_path(archive, entry->name, archive->text);
    if(stat(furi_string_get_cstr(archive->text), &info) == 0) {
        furi_string_printf(archive->text, "%ld bytes", (long)info.st_size);
    } else {
        furi_string_set(archive->text, "Size unknown");
    }
    archive_show_message(archive, entry->name, furi_string_get_cstr(archive->text));
}

/* Removes the last path component. Returns false when already at the root. */
static bool archive_go_up(Archive* archive) {
    const char* path = furi_string_get_cstr(archive->path);
    const char* slash = strrchr(path, '/');
    if(furi_string_size(archive->path) <= 1 || !slash) {
        return false;
    }
    char parent[256];
    const size_t length = (slash == path) ? 1 : (size_t)(slash - path);
    if(length >= sizeof(parent)) {
        return false;
    }
    memcpy(parent, path, length);
    parent[length] = '\0';
    furi_string_set(archive->path, parent);
    return true;
}

static bool archive_custom_event_callback(void* context, uint32_t event) {
    Archive* archive = context;
    if(event == ArchiveCustomEventDialogDone) {
        /* An empty or unreadable folder has nothing to show: step out of it. */
        if(archive->count == 0 && !archive_go_up(archive)) {
            view_dispatcher_stop(archive->view_dispatcher);
            return true;
        }
        archive_show_directory(archive);
        return true;
    }
    if(event < archive->count) {
        archive_open_entry(archive, event);
        return true;
    }
    return false;
}

static bool archive_back_event_callback(void* context) {
    Archive* archive = context;
    if(archive->showing_dialog && archive->count > 0) {
        archive_show_directory(archive);
        return true;
    }
    if(archive_go_up(archive)) {
        archive_show_directory(archive);
        return true;
    }
    return false; /* at the root: close the app */
}

int32_t archive_app(void* p) {
    UNUSED(p);
    Archive* archive = calloc(1, sizeof(Archive));
    furi_check(archive);
    archive->path = furi_string_alloc_set("/");
    archive->text = furi_string_alloc();
    archive->gui = furi_record_open(RECORD_GUI);
    archive->sd_present = storage_sd_is_present(furi_record_open(RECORD_STORAGE));
    furi_record_close(RECORD_STORAGE);

    archive->view_dispatcher = view_dispatcher_alloc();
    view_dispatcher_set_event_callback_context(archive->view_dispatcher, archive);
    view_dispatcher_set_custom_event_callback(archive->view_dispatcher, archive_custom_event_callback);
    view_dispatcher_set_navigation_event_callback(archive->view_dispatcher, archive_back_event_callback);
    archive->submenu = submenu_alloc();
    view_dispatcher_add_view(archive->view_dispatcher, ArchiveViewSubmenu, submenu_get_view(archive->submenu));
    archive->dialog_ex = dialog_ex_alloc();
    view_dispatcher_add_view(archive->view_dispatcher, ArchiveViewDialogEx, dialog_ex_get_view(archive->dialog_ex));
    view_dispatcher_attach_to_gui(archive->view_dispatcher, archive->gui, ViewDispatcherTypeFullscreen);

    archive_show_directory(archive);
    view_dispatcher_run(archive->view_dispatcher);

    view_dispatcher_remove_view(archive->view_dispatcher, ArchiveViewSubmenu);
    submenu_free(archive->submenu);
    view_dispatcher_remove_view(archive->view_dispatcher, ArchiveViewDialogEx);
    dialog_ex_free(archive->dialog_ex);
    view_dispatcher_free(archive->view_dispatcher);
    furi_record_close(RECORD_GUI);
    furi_string_free(archive->path);
    furi_string_free(archive->text);
    free(archive);
    return 0;
}
