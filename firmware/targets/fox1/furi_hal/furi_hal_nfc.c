#include <furi.h>
#include <furi_hal_bus.h>
#include <furi_hal_nfc.h>

#include <string.h>

#include <drivers/pn532.h>
#include <nfc/nfc_platform.h>

#include "driver/gpio.h"
#include "furi_hal_resources.h"

/* The PN532 on I2C (address 0x24). RSTPD_N (GPIO15) low holds it in
 * power-down; it is powered while someone holds the HAL (furi_hal_nfc_start,
 * furi_hal_nfc_acquire or an Nfc instance of lib/nfc). */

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

static FuriMutex* nfc_mutex; /* guards `busy` */
static bool nfc_busy;
static bool nfc_powered;

static bool nfc_reserve(void) {
    if(!nfc_mutex) furi_hal_nfc_init();
    furi_mutex_acquire(nfc_mutex, FuriWaitForever);
    const bool reserved = !nfc_busy;
    nfc_busy = true;
    furi_mutex_release(nfc_mutex);
    return reserved;
}

static void nfc_unreserve(void) {
    furi_mutex_acquire(nfc_mutex, FuriWaitForever);
    nfc_busy = false;
    furi_mutex_release(nfc_mutex);
}

static bool nfc_power_up(void) {
    if(nfc_powered) return true;
    gpio_set_level(FOX_PIN_NFC_RST, 0);
    furi_delay_ms(5);
    gpio_set_level(FOX_PIN_NFC_RST, 1);
    furi_delay_ms(20);
    Pn532Version version;
    /* The first command after power-up also wakes the chip, so allow one retry. */
    if(!pn532_get_firmware_version(&pn532, &version) && !pn532_get_firmware_version(&pn532, &version)) {
        gpio_set_level(FOX_PIN_NFC_RST, 0);
        return false;
    }
    if(!pn532_sam_configuration(&pn532)) {
        gpio_set_level(FOX_PIN_NFC_RST, 0);
        return false;
    }
    nfc_powered = true;
    return true;
}

static void nfc_power_down(void) {
    gpio_set_level(FOX_PIN_NFC_RST, 0);
    nfc_powered = false;
}

/* ---- simple reader ---- */

bool furi_hal_nfc_start(void) {
    if(!nfc_reserve()) {
        return false;
    }
    if(!nfc_power_up()) {
        nfc_unreserve();
        return false;
    }
    return true;
}

void furi_hal_nfc_stop(void) {
    nfc_power_down();
    nfc_unreserve();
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

/* ---- lib/nfc platform ---- */

static const Pn532* platform_acquire(void) {
    return furi_hal_nfc_start() ? &pn532 : NULL;
}

static void platform_release(void) {
    furi_hal_nfc_stop();
}

static NfcPlatformThread*
    platform_thread_start(const char* name, uint32_t stack_size, int32_t (*body)(void*), void* context) {
    FuriThread* thread = furi_thread_alloc_ex(name, stack_size, body, context);
    furi_thread_start(thread);
    return (NfcPlatformThread*)thread;
}

static void platform_thread_join(NfcPlatformThread* thread) {
    furi_thread_join((FuriThread*)thread);
    furi_thread_free((FuriThread*)thread);
}

static const NfcPlatform platform = {
    .acquire = platform_acquire,
    .release = platform_release,
    .thread_start = platform_thread_start,
    .thread_join = platform_thread_join,
    .delay_ms = furi_delay_ms,
    .get_tick_ms = furi_get_tick,
};

/* ---- Flipper-compatible ---- */

FuriHalNfcError furi_hal_nfc_init(void) {
    if(!nfc_mutex) {
        nfc_mutex = furi_mutex_alloc(FuriMutexTypeNormal);
        nfc_platform_set(&platform);
    }
    return FuriHalNfcErrorNone;
}

FuriHalNfcError furi_hal_nfc_is_hal_ready(void) {
    if(nfc_powered) {
        return FuriHalNfcErrorNone;
    }
    if(!furi_hal_nfc_start()) {
        return FuriHalNfcErrorCommunication;
    }
    furi_hal_nfc_stop();
    return FuriHalNfcErrorNone;
}

FuriHalNfcError furi_hal_nfc_acquire(void) {
    if(!nfc_reserve()) {
        return FuriHalNfcErrorBusy;
    }
    if(!nfc_power_up()) {
        nfc_unreserve();
        return FuriHalNfcErrorCommunication;
    }
    return FuriHalNfcErrorNone;
}

FuriHalNfcError furi_hal_nfc_release(void) {
    furi_hal_nfc_stop();
    return FuriHalNfcErrorNone;
}

FuriHalNfcError furi_hal_nfc_low_power_mode_start(void) {
    if(!nfc_powered) return FuriHalNfcErrorNone;
    return pn532_rf_field(&pn532, false) ? FuriHalNfcErrorNone : FuriHalNfcErrorCommunication;
}

FuriHalNfcError furi_hal_nfc_low_power_mode_stop(void) {
    return nfc_power_up() ? FuriHalNfcErrorNone : FuriHalNfcErrorCommunication;
}

FuriHalNfcError furi_hal_nfc_set_mode(FuriHalNfcMode mode, FuriHalNfcTech tech) {
    if(mode >= FuriHalNfcModeNum || tech == FuriHalNfcTechIso15693 || tech >= FuriHalNfcTechNum) {
        return FuriHalNfcErrorCommunication;
    }
    return nfc_powered ? FuriHalNfcErrorNone : FuriHalNfcErrorCommunication;
}

FuriHalNfcError furi_hal_nfc_reset_mode(void) {
    if(!nfc_powered) return FuriHalNfcErrorNone;
    pn532_in_release(&pn532, 0);
    return pn532_rf_field(&pn532, false) ? FuriHalNfcErrorNone : FuriHalNfcErrorCommunication;
}

FuriHalNfcError furi_hal_nfc_field_detect_start(void) {
    if(!nfc_powered) return FuriHalNfcErrorCommunication;
    return pn532_rf_field(&pn532, false) ? FuriHalNfcErrorNone : FuriHalNfcErrorCommunication;
}

FuriHalNfcError furi_hal_nfc_field_detect_stop(void) {
    return FuriHalNfcErrorNone;
}

bool furi_hal_nfc_field_is_present(void) {
    uint8_t status = 0;
    return nfc_powered && pn532_read_register(&pn532, PN532_REG_CIU_STATUS1, &status) &&
           (status & PN532_CIU_RF_ON);
}

FuriHalNfcError furi_hal_nfc_poller_field_on(void) {
    if(!nfc_powered) return FuriHalNfcErrorCommunication;
    return pn532_rf_field(&pn532, true) ? FuriHalNfcErrorNone : FuriHalNfcErrorCommunication;
}
