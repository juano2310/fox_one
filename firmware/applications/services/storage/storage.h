#pragma once

#include <furi.h>
#include <furi_hal_sd.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * The storage service: mounts the microSD card at /ext and lets the phone
 * browse it. Files are read and written with the C library (fopen, opendir)
 * under STORAGE_EXT_PATH_PREFIX.
 */
#define RECORD_STORAGE "storage"
#define STORAGE_EXT_PATH_PREFIX FURI_HAL_SD_MOUNT_POINT

typedef struct Storage Storage;

bool storage_sd_is_present(Storage* storage);

/*
 * Helpers for applications that keep their own files on the card, each in a
 * folder of its own: /ext/subghz, /ext/infrared, /ext/lfrfid.
 */
#define STORAGE_NAME_MAX 24
#define STORAGE_PATH_MAX 192

/**
 * Build "/ext/<folder>/<name><extension>" from a name the user typed.
 * Characters that do not belong in a file name become '_'. False if the name
 * is empty or too long.
 */
bool storage_build_path(char* out, size_t out_size, const char* folder, const char* name, const char* extension);
/** Create /ext/<folder> if it is not there yet. */
bool storage_ensure_folder(const char* folder);
/**
 * The files in /ext/<folder> that end in `extension`, without the extension,
 * in alphabetical order. Returns how many were written to `names`.
 */
size_t storage_list_files(const char* folder, const char* extension, char names[][STORAGE_NAME_MAX + 1], size_t max);
bool storage_file_exists(const char* path);
bool storage_remove(const char* path);

#ifdef __cplusplus
}
#endif
