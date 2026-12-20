#pragma once

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Where the card appears in the file system, as on a Flipper. */
/* A target may override where the card appears (the host target points it at a folder). */
#ifndef FURI_HAL_SD_MOUNT_POINT
#define FURI_HAL_SD_MOUNT_POINT "/ext"
#endif

/** Mount the microSD card. Returns false when there is no usable card. */
bool furi_hal_sd_mount(void);
bool furi_hal_sd_is_mounted(void);

#ifdef __cplusplus
}
#endif
