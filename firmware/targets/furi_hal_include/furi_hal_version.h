#pragma once

#ifdef __cplusplus
extern "C" {
#endif

const char* furi_hal_version_get_name(void);
const char* furi_hal_version_get_target(void);
const char* furi_hal_version_get_firmware_version(void);

/** Version of the link protocol (docs/PROTOCOL.md). */
int furi_hal_version_get_api(void);

#ifdef __cplusplus
}
#endif
