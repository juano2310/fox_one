/* Flipper's Sub-GHz device facade (lib/subghz/devices/devices.h) and the one
 * device Fox One has, "cc1101_int": both CC1101s behind furi_hal_subghz.
 *
 * Compiled with the applications because it needs furi and the HAL; lib/
 * stays free of both. Unlike Flipper, a NULL device is not a crash: getters
 * return false or 0 and the rest do nothing, because apps probe for
 * "cc1101_ext" and Fox One answers NULL. */

#include <string.h>

#include <furi.h>
#include <furi_hal.h>

#include <subghz/devices/cc1101_configs.h>
#include <subghz/devices/cc1101_int/cc1101_int_interconnect.h>
#include <subghz/devices/devices.h>
#include <subghz/devices/registry.h>

#define TAG "SubGhzDevices"

/* ---- cc1101_int ---- */

static bool cc1101_int_is_frequency_valid(uint32_t frequency) {
    const bool valid = furi_hal_subghz_is_frequency_valid(frequency);
    if(!valid) {
        furi_crash("SubGhz: Incorrect frequency.");
    }
    return valid;
}

static uint32_t cc1101_int_set_frequency(uint32_t frequency) {
    cc1101_int_is_frequency_valid(frequency);
    return furi_hal_subghz_set_frequency_and_path(frequency);
}

static bool cc1101_int_start_async_tx(void* callback, void* context) {
    return furi_hal_subghz_start_async_tx((FuriHalSubGhzAsyncTxCallback)callback, context);
}

static void cc1101_int_start_async_rx(void* callback, void* context) {
    furi_hal_subghz_start_async_rx((FuriHalSubGhzCaptureCallback)callback, context);
}

static void cc1101_int_load_preset(FuriHalSubGhzPreset preset, uint8_t* preset_data) {
    const uint8_t* regs = subghz_device_cc1101_preset_regs(preset);
    if(regs) {
        furi_hal_subghz_load_custom_preset(regs);
    } else {
        /* IDLE and Custom: the caller's table, as on a Flipper. */
        furi_hal_subghz_load_custom_preset(preset_data);
    }
}

static bool cc1101_int_begin(void) {
    furi_hal_subghz_init();
    return true;
}

static bool cc1101_int_is_connect(void) {
    return true;
}

static const SubGhzDeviceInterconnect cc1101_int_interconnect = {
    .begin = cc1101_int_begin,
    .end = furi_hal_subghz_shutdown,
    .is_connect = cc1101_int_is_connect,
    .reset = furi_hal_subghz_reset,
    .sleep = furi_hal_subghz_sleep,
    .idle = furi_hal_subghz_idle,
    .load_preset = cc1101_int_load_preset,
    .set_frequency = cc1101_int_set_frequency,
    .is_frequency_valid = furi_hal_subghz_is_frequency_valid,
    .set_async_mirror_pin = furi_hal_subghz_set_async_mirror_pin,
    .get_data_gpio = furi_hal_subghz_get_data_gpio,

    .set_tx = furi_hal_subghz_tx,
    .flush_tx = furi_hal_subghz_flush_tx,
    .start_async_tx = cc1101_int_start_async_tx,
    .is_async_complete_tx = furi_hal_subghz_is_async_tx_complete,
    .stop_async_tx = furi_hal_subghz_stop_async_tx,

    .set_rx = furi_hal_subghz_rx,
    .flush_rx = furi_hal_subghz_flush_rx,
    .start_async_rx = cc1101_int_start_async_rx,
    .stop_async_rx = furi_hal_subghz_stop_async_rx,

    .get_rssi = furi_hal_subghz_get_rssi,
    .get_lqi = furi_hal_subghz_get_lqi,

    .rx_pipe_not_empty = furi_hal_subghz_rx_pipe_not_empty,
    .is_rx_data_crc_valid = furi_hal_subghz_is_rx_data_crc_valid,
    .read_packet = furi_hal_subghz_read_packet,
    .write_packet = furi_hal_subghz_write_packet,
};

const SubGhzDevice subghz_device_cc1101_int = {
    .name = SUBGHZ_DEVICE_CC1101_INT_NAME,
    .interconnect = &cc1101_int_interconnect,
};

/* ---- the registry ---- */

static const SubGhzDevice* const registry_devices[] = {&subghz_device_cc1101_int};
static int registry_users;

void subghz_device_registry_init(void) {
    registry_users++;
}

void subghz_device_registry_deinit(void) {
    if(registry_users > 0) {
        registry_users--;
    }
}

bool subghz_device_registry_is_valid(void) {
    return registry_users > 0;
}

const SubGhzDevice* subghz_device_registry_get_by_name(const char* name) {
    if(!name) {
        return NULL;
    }
    for(size_t i = 0; i < COUNT_OF(registry_devices); i++) {
        if(strcmp(registry_devices[i]->name, name) == 0) {
            return registry_devices[i];
        }
    }
    return NULL;
}

const SubGhzDevice* subghz_device_registry_get_by_index(size_t index) {
    return index < COUNT_OF(registry_devices) ? registry_devices[index] : NULL;
}

size_t subghz_device_registry_count(void) {
    return COUNT_OF(registry_devices);
}

/* ---- the facade ---- */

/* Several apps call init/deinit in pairs, some more than once: counted, not checked. */
void subghz_devices_init(void) {
    subghz_device_registry_init();
}

void subghz_devices_deinit(void) {
    subghz_device_registry_deinit();
}

const SubGhzDevice* subghz_devices_get_by_name(const char* device_name) {
    const SubGhzDevice* device = subghz_device_registry_get_by_name(device_name);
    if(!device) {
        FURI_LOG_I(TAG, "No device \"%s\"", device_name ? device_name : "(null)");
    }
    return device;
}

const char* subghz_devices_get_name(const SubGhzDevice* device) {
    return device ? device->name : NULL;
}

#define CALL(device, fn, ...)                              \
    do {                                                   \
        if((device) && (device)->interconnect->fn) {       \
            (device)->interconnect->fn(__VA_ARGS__);       \
        }                                                  \
    } while(0)
#define GET(device, fn, fallback, ...) \
    (((device) && (device)->interconnect->fn) ? (device)->interconnect->fn(__VA_ARGS__) : (fallback))

bool subghz_devices_begin(const SubGhzDevice* device) {
    return GET(device, begin, false);
}

void subghz_devices_end(const SubGhzDevice* device) {
    CALL(device, end);
}

bool subghz_devices_is_connect(const SubGhzDevice* device) {
    return GET(device, is_connect, false);
}

void subghz_devices_reset(const SubGhzDevice* device) {
    CALL(device, reset);
}

void subghz_devices_sleep(const SubGhzDevice* device) {
    CALL(device, sleep);
}

void subghz_devices_idle(const SubGhzDevice* device) {
    CALL(device, idle);
}

void subghz_devices_load_preset(const SubGhzDevice* device, FuriHalSubGhzPreset preset, uint8_t* preset_data) {
    CALL(device, load_preset, preset, preset_data);
}

uint32_t subghz_devices_set_frequency(const SubGhzDevice* device, uint32_t frequency) {
    return GET(device, set_frequency, 0, frequency);
}

bool subghz_devices_is_frequency_valid(const SubGhzDevice* device, uint32_t frequency) {
    return GET(device, is_frequency_valid, false, frequency);
}

void subghz_devices_set_async_mirror_pin(const SubGhzDevice* device, const GpioPin* gpio) {
    CALL(device, set_async_mirror_pin, gpio);
}

const GpioPin* subghz_devices_get_data_gpio(const SubGhzDevice* device) {
    return GET(device, get_data_gpio, NULL);
}

bool subghz_devices_set_tx(const SubGhzDevice* device) {
    return GET(device, set_tx, false);
}

void subghz_devices_flush_tx(const SubGhzDevice* device) {
    CALL(device, flush_tx);
}

bool subghz_devices_start_async_tx(const SubGhzDevice* device, void* callback, void* context) {
    return GET(device, start_async_tx, false, callback, context);
}

bool subghz_devices_is_async_complete_tx(const SubGhzDevice* device) {
    return GET(device, is_async_complete_tx, false);
}

void subghz_devices_stop_async_tx(const SubGhzDevice* device) {
    CALL(device, stop_async_tx);
}

void subghz_devices_set_rx(const SubGhzDevice* device) {
    CALL(device, set_rx);
}

void subghz_devices_flush_rx(const SubGhzDevice* device) {
    CALL(device, flush_rx);
}

void subghz_devices_start_async_rx(const SubGhzDevice* device, void* callback, void* context) {
    CALL(device, start_async_rx, callback, context);
}

void subghz_devices_stop_async_rx(const SubGhzDevice* device) {
    CALL(device, stop_async_rx);
}

float subghz_devices_get_rssi(const SubGhzDevice* device) {
    return GET(device, get_rssi, 0.0f);
}

uint8_t subghz_devices_get_lqi(const SubGhzDevice* device) {
    return GET(device, get_lqi, 0);
}

bool subghz_devices_rx_pipe_not_empty(const SubGhzDevice* device) {
    return GET(device, rx_pipe_not_empty, false);
}

bool subghz_devices_is_rx_data_crc_valid(const SubGhzDevice* device) {
    return GET(device, is_rx_data_crc_valid, false);
}

void subghz_devices_read_packet(const SubGhzDevice* device, uint8_t* data, uint8_t* size) {
    CALL(device, read_packet, data, size);
}

void subghz_devices_write_packet(const SubGhzDevice* device, const uint8_t* data, uint8_t size) {
    CALL(device, write_packet, data, size);
}
