#include <furi.h>
#include <furi_hal_sd.h>

#include "driver/sdspi_host.h"
#include "driver/spi_common.h"
#include "esp_vfs_fat.h"
#include "furi_hal_resources.h"
#include "sdmmc_cmd.h"

#define TAG "FuriHalSd"

static sdmmc_card_t* card;
static bool mounted;

bool furi_hal_sd_mount(void) {
    if(mounted) {
        return true;
    }
    /* The card sits on the SPI bus that furi_hal_bus_init() already set up. */
    sdmmc_host_t host = SDSPI_HOST_DEFAULT();
    host.slot = SPI2_HOST;
    sdspi_device_config_t slot = SDSPI_DEVICE_CONFIG_DEFAULT();
    slot.gpio_cs = FOX_PIN_SD_CS;
    slot.host_id = SPI2_HOST;
    const esp_vfs_fat_sdmmc_mount_config_t mount = {
        .format_if_mount_failed = false,
        .max_files = 4,
        .allocation_unit_size = 16 * 1024,
    };
    const esp_err_t err = esp_vfs_fat_sdspi_mount(FURI_HAL_SD_MOUNT_POINT, &host, &slot, &mount, &card);
    if(err != ESP_OK) {
        FURI_LOG_W(TAG, "No SD card (%s)", esp_err_to_name(err));
        return false;
    }
    mounted = true;
    FURI_LOG_I(TAG, "SD card mounted at %s", FURI_HAL_SD_MOUNT_POINT);
    return true;
}

bool furi_hal_sd_is_mounted(void) {
    return mounted;
}
