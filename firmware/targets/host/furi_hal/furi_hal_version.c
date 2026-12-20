#include <furi_hal_version.h>

const char* furi_hal_version_get_name(void) {
    return "Fox One";
}

const char* furi_hal_version_get_target(void) {
    return "host";
}

const char* furi_hal_version_get_firmware_version(void) {
    return "0.1.0";
}

int furi_hal_version_get_api(void) {
    return 2; /* docs/PROTOCOL.md */
}
