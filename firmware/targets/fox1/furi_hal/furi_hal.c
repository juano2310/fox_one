#include <furi.h>
#include <furi_hal.h>

#include "furi_hal_resources.h"
#include "nvs_flash.h"

#define TAG "FuriHal"

void furi_hal_init(void) {
    /* First, as the log goes over USB: lines logged before it are lost. */
    furi_hal_usb_init();

    /* The Bluetooth controller keeps its calibration data in NVS. */
    esp_err_t err = nvs_flash_init();
    if(err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        furi_check(nvs_flash_erase() == ESP_OK);
        err = nvs_flash_init();
    }
    furi_check(err == ESP_OK);

    furi_hal_resources_init();
    furi_hal_bus_init();
    furi_hal_nfc_init();
    FURI_LOG_I(TAG, "Init OK: %s, target %s", furi_hal_version_get_name(), furi_hal_version_get_target());
}
