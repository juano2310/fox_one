#include "storage.h"

#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include <furi_hal.h>
#include <rpc/rpc.h>

#define TAG "StorageSrv"
#define STORAGE_LIST_MAX 64 /* entries in one storage.list answer */
#define STORAGE_LIST_BYTES 6144 /* stop adding entries past this, under the rpc service's 8192 */
#define STORAGE_RPC_PATH_MAX 256

struct Storage {
    bool sd_present;
};

bool storage_sd_is_present(Storage* storage) {
    furi_check(storage);
    return storage->sd_present;
}

bool storage_build_path(char* out, size_t out_size, const char* folder, const char* name, const char* extension) {
    char clean[STORAGE_NAME_MAX + 1];
    const size_t length = strlen(name);
    if(length == 0 || length > STORAGE_NAME_MAX) {
        return false;
    }
    for(size_t i = 0; i < length; i++) {
        const char c = name[i];
        const bool keep = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' ||
                          c == '-' || (c == ' ' && i > 0 && i + 1 < length);
        clean[i] = keep ? c : '_';
    }
    clean[length] = '\0';
    const int written = snprintf(out, out_size, "%s/%s/%s%s", STORAGE_EXT_PATH_PREFIX, folder, clean, extension);
    return written > 0 && (size_t)written < out_size;
}

bool storage_ensure_folder(const char* folder) {
    char path[STORAGE_PATH_MAX];
    struct stat info;
    if(snprintf(path, sizeof(path), "%s/%s", STORAGE_EXT_PATH_PREFIX, folder) >= (int)sizeof(path)) {
        return false;
    }
    if(stat(path, &info) == 0) {
        return S_ISDIR(info.st_mode);
    }
    return mkdir(path, 0775) == 0;
}

static int storage_compare_names(const void* a, const void* b) {
    return strcmp(a, b);
}

size_t storage_list_files(const char* folder, const char* extension, char names[][STORAGE_NAME_MAX + 1], size_t max) {
    char path[STORAGE_PATH_MAX];
    if(snprintf(path, sizeof(path), "%s/%s", STORAGE_EXT_PATH_PREFIX, folder) >= (int)sizeof(path)) {
        return 0;
    }
    DIR* dir = opendir(path);
    if(!dir) {
        return 0;
    }
    const size_t extension_length = strlen(extension);
    size_t count = 0;
    struct dirent* entry;
    while(count < max && (entry = readdir(dir)) != NULL) {
        const size_t length = strlen(entry->d_name);
        if(length <= extension_length || length - extension_length > STORAGE_NAME_MAX || entry->d_name[0] == '.' ||
           strcmp(entry->d_name + length - extension_length, extension) != 0) {
            continue;
        }
        memcpy(names[count], entry->d_name, length - extension_length);
        names[count][length - extension_length] = '\0';
        count++;
    }
    closedir(dir);
    qsort(names, count, sizeof(names[0]), storage_compare_names);
    return count;
}

bool storage_file_exists(const char* path) {
    struct stat info;
    return stat(path, &info) == 0;
}

bool storage_remove(const char* path) {
    return remove(path) == 0;
}

/* Builds "/ext" + path. Rejects anything that could climb out of the card.
 * "/" is the card; "/ext/..." (the card's name on a Flipper) is accepted too. */
static bool storage_resolve(const char* path, char* out, size_t out_size) {
    if(!path || path[0] != '/' || strstr(path, "..") != NULL) {
        return false;
    }
    if(strncmp(path, "/ext", 4) == 0 && (path[4] == '\0' || path[4] == '/')) {
        path = path[4] == '\0' ? "/" : path + 4;
    }
    const int written = snprintf(out, out_size, "%s%s", STORAGE_EXT_PATH_PREFIX, strcmp(path, "/") == 0 ? "" : path);
    return written > 0 && (size_t)written < out_size;
}

/* storage.list {"path": "/subghz", "from": 0} -> {"entries": [{"n": name, "d": is_dir, "s": size}], "more": bool}
 * A long folder comes in pages: "more" asks for another call with "from" past these entries. */
static void storage_rpc_list(Rpc* rpc, const RpcRequest* request, void* context) {
    Storage* storage = context;
    char full[STORAGE_RPC_PATH_MAX];
    if(!storage->sd_present) {
        rpc_send_error(rpc, request, "no sd card");
        return;
    }
    if(!storage_resolve(json_get_string(request->args, "path", "/"), full, sizeof(full))) {
        rpc_send_error(rpc, request, "bad path");
        return;
    }
    DIR* dir = opendir(full);
    if(!dir) {
        rpc_send_error(rpc, request, "not found");
        return;
    }

    int32_t from = 0;
    json_get_int(request->args, "from", &from);

    JsonWriter* json = rpc_response_begin(rpc, request);
    json_key(json, "entries");
    json_array_begin(json);
    int32_t index = 0;
    size_t count = 0;
    bool more = false;
    struct dirent* entry;
    while((entry = readdir(dir)) != NULL) {
        if(strcmp(entry->d_name, ".") == 0 || strcmp(entry->d_name, "..") == 0) {
            continue; /* FAT does not list these, other file systems do */
        }
        if(index++ < from) {
            continue; /* sent in an earlier page */
        }
        if(count >= STORAGE_LIST_MAX || json_writer_size(json) > STORAGE_LIST_BYTES) {
            more = true;
            break;
        }
        char child[STORAGE_RPC_PATH_MAX + 16];
        struct stat info;
        int32_t size = 0;
        if(snprintf(child, sizeof(child), "%s/%.200s", full, entry->d_name) < (int)sizeof(child) &&
           stat(child, &info) == 0) {
            size = info.st_size > INT32_MAX ? INT32_MAX : (int32_t)info.st_size;
        }
        json_object_begin(json);
        json_kv_string(json, "n", entry->d_name);
        json_kv_bool(json, "d", entry->d_type == DT_DIR);
        json_kv_int(json, "s", size);
        json_object_end(json);
        count++;
    }
    json_array_end(json);
    json_kv_bool(json, "more", more);
    rpc_response_end(rpc);
    closedir(dir);
}

int32_t storage_srv(void* p) {
    UNUSED(p);
    Storage* storage = calloc(1, sizeof(Storage));
    furi_check(storage);
    storage->sd_present = furi_hal_sd_mount();
    furi_record_create(RECORD_STORAGE, storage);

    Rpc* rpc = furi_record_open(RECORD_RPC);
    rpc_add_handler(rpc, "storage.list", storage_rpc_list, storage);
    FURI_LOG_I(TAG, "Started, SD card %s", storage->sd_present ? "mounted" : "absent");
    for(;;) {
        furi_delay_ms(60000);
    }
    return 0;
}
