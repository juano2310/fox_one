#include <furi_hal_version.h>

#define FOX_FIRMWARE_VERSION "0.1.0"
#define FOX_PROTOCOL_API 2

const char* furi_hal_version_get_name(void) {
    return "Fox One";
}

const char* furi_hal_version_get_target(void) {
    return "fox1";
}

const char* furi_hal_version_get_firmware_version(void) {
    return FOX_FIRMWARE_VERSION;
}

int furi_hal_version_get_api(void) {
    return FOX_PROTOCOL_API;
}
