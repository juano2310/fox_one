#include <sys/stat.h>

#include <furi.h>
#include <furi_hal_sd.h>

/* The "card" is a folder: the Makefile sets FURI_HAL_SD_MOUNT_POINT to it. */

static bool mounted;

bool furi_hal_sd_mount(void) {
    struct stat info;
    mounted = stat(FURI_HAL_SD_MOUNT_POINT, &info) == 0 && S_ISDIR(info.st_mode);
    if(mounted) {
        FURI_LOG_I("FuriHalSd", "Using folder %s as the SD card", FURI_HAL_SD_MOUNT_POINT);
    } else {
        FURI_LOG_W("FuriHalSd", "No folder %s: running without an SD card", FURI_HAL_SD_MOUNT_POINT);
    }
    return mounted;
}

bool furi_hal_sd_is_mounted(void) {
    return mounted;
}
