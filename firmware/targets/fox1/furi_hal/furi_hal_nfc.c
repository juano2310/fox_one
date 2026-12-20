#include <furi.h>
#include <furi_hal_bus.h>
#include <furi_hal_nfc.h>

#include <string.h>

#include <drivers/pn532.h>

#include "driver/gpio.h"
#include "furi_hal_resources.h"

#define NFC_I2C_TIMEOUT_MS 50

static bool nfc_write(void* bus, const uint8_t* data, size_t length) {
    UNUSED(bus);
    return furi_hal_i2c_tx(FuriHalI2cDeviceNfc, data, length, NFC_I2C_TIMEOUT_MS);
}

static bool nfc_read(void* bus, uint8_t* data, size_t length) {
    UNUSED(bus);
    return furi_hal_i2c_rx(FuriHalI2cDeviceNfc, data, length, NFC_I2C_TIMEOUT_MS);
}

static const Pn532 pn532 = {
    .write = nfc_write,
    .read = nfc_read,
    .delay_ms = furi_delay_ms,
    .bus = NULL,
};

bool furi_hal_nfc_start(void) {
    gpio_set_level(FOX_PIN_NFC_RST, 0);
    furi_delay_ms(5);
    gpio_set_level(FOX_PIN_NFC_RST, 1);
    furi_delay_ms(20);
    Pn532Version version;
    /* The first command after power-up also wakes the chip, so allow one retry. */
    if(!pn532_get_firmware_version(&pn532, &version) && !pn532_get_firmware_version(&pn532, &version)) {
        furi_hal_nfc_stop();
        return false;
    }
    return pn532_sam_configuration(&pn532);
}

void furi_hal_nfc_stop(void) {
    gpio_set_level(FOX_PIN_NFC_RST, 0);
}

bool furi_hal_nfc_get_version(uint8_t* ic, uint8_t* major, uint8_t* minor) {
    Pn532Version version;
    if(!pn532_get_firmware_version(&pn532, &version)) {
        return false;
    }
    if(ic) *ic = version.ic;
    if(major) *major = version.version;
    if(minor) *minor = version.revision;
    return true;
}

bool furi_hal_nfc_poll_a(FuriHalNfcTargetA* target, uint32_t timeout_ms) {
    furi_check(target);
    Pn532TargetA found;
    if(!pn532_read_passive_target_a(&pn532, &found, timeout_ms)) {
        return false;
    }
    memcpy(target->atqa, found.atqa, sizeof(target->atqa));
    target->sak = found.sak;
    target->uid_length = found.uid_length;
    memcpy(target->uid, found.uid, found.uid_length);
    return true;
}
