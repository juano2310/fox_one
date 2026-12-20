#include <furi.h>
#include <furi_hal_bus.h>
#include <furi_hal_subghz.h>

#include <drivers/cc1101.h>

#include "driver/gpio.h"
#include "furi_hal_pulse.h"
#include "furi_hal_resources.h"

#define CC1101_CRYSTAL_HZ 26000000

static bool radio_transfer(void* bus, const uint8_t* tx, uint8_t* rx, size_t length) {
    return furi_hal_spi_trx((FuriHalSpiDevice)(uintptr_t)bus, tx, rx, length);
}

static const Cc1101 radios[FuriHalSubGhzRadioCount] = {
    [FuriHalSubGhzRadio433] =
        {.transfer = radio_transfer, .bus = (void*)(uintptr_t)FuriHalSpiDeviceSubGhz433, .crystal_hz = CC1101_CRYSTAL_HZ},
    [FuriHalSubGhzRadio915] =
        {.transfer = radio_transfer, .bus = (void*)(uintptr_t)FuriHalSpiDeviceSubGhz915, .crystal_hz = CC1101_CRYSTAL_HZ},
};

/* The radio currently in receive, or FuriHalSubGhzRadioCount when both are idle. */
static FuriHalSubGhzRadio active = FuriHalSubGhzRadioCount;

/* Each radio's GDO0: demodulated data out while receiving, data in while sending. */
static const int data_pins[FuriHalSubGhzRadioCount] = {
    [FuriHalSubGhzRadio433] = FOX_PIN_CC1101_433_GDO0,
    [FuriHalSubGhzRadio915] = FOX_PIN_CC1101_915_GDO0,
};
static FuriHalPulseRx* capture;

/* A gap longer than this ends a burst. Princeton's own gap is about 12 ms. */
#define SUBGHZ_IDLE_US 30000

/* The CC1101 tunes 300-348, 387-464 and 779-928 MHz. */
static bool band_low(uint32_t hz) {
    return (hz >= 300000000 && hz <= 348000000) || (hz >= 387000000 && hz <= 464000000);
}

static bool band_high(uint32_t hz) {
    return hz >= 779000000 && hz <= 928000000;
}

bool furi_hal_subghz_probe(FuriHalSubGhzRadio radio, uint8_t* partnum, uint8_t* version) {
    furi_check(radio < FuriHalSubGhzRadioCount);
    if(active == radio) {
        active = FuriHalSubGhzRadioCount; /* the probe resets the chip */
    }
    return cc1101_probe(&radios[radio], partnum, version);
}

bool furi_hal_subghz_is_frequency_valid(uint32_t frequency_hz) {
    return band_low(frequency_hz) || band_high(frequency_hz);
}

void furi_hal_subghz_idle(void) {
    if(capture) {
        furi_hal_pulse_rx_stop(capture);
        capture = NULL;
    }
    for(size_t i = 0; i < FuriHalSubGhzRadioCount; i++) {
        cc1101_strobe(&radios[i], CC1101_STROBE_SIDLE);
    }
    active = FuriHalSubGhzRadioCount;
}

bool furi_hal_subghz_rx(uint32_t frequency_hz) {
    if(!furi_hal_subghz_is_frequency_valid(frequency_hz)) {
        return false;
    }
    furi_hal_subghz_idle();
    const FuriHalSubGhzRadio radio = band_low(frequency_hz) ? FuriHalSubGhzRadio433 : FuriHalSubGhzRadio915;
    const Cc1101* chip = &radios[radio];
    /* Calibrate the synthesiser automatically on every idle-to-receive change. */
    if(!cc1101_write_reg(chip, CC1101_REG_MCSM0, 0x18)) {
        return false;
    }
    cc1101_set_frequency(chip, frequency_hz);
    if(!cc1101_strobe(chip, CC1101_STROBE_SRX)) {
        return false;
    }
    active = radio;
    return true;
}

int16_t furi_hal_subghz_get_rssi(void) {
    uint8_t raw = 0x80; /* reads as -138 dBm, the floor */
    if(active < FuriHalSubGhzRadioCount) {
        cc1101_read_status(&radios[active], CC1101_STATUS_RSSI, &raw);
    }
    return cc1101_rssi_to_dbm(raw);
}

static FuriHalSubGhzRadio radio_for(uint32_t frequency_hz) {
    return band_low(frequency_hz) ? FuriHalSubGhzRadio433 : FuriHalSubGhzRadio915;
}

bool furi_hal_subghz_start_async_rx(uint32_t frequency_hz) {
    if(!furi_hal_subghz_is_frequency_valid(frequency_hz)) {
        return false;
    }
    furi_hal_subghz_idle();
    const FuriHalSubGhzRadio radio = radio_for(frequency_hz);
    const Cc1101* chip = &radios[radio];
    if(!cc1101_load_ook_async(chip)) {
        return false;
    }
    cc1101_set_frequency(chip, frequency_hz);
    if(!cc1101_strobe(chip, CC1101_STROBE_SRX)) {
        return false;
    }
    capture = furi_hal_pulse_rx_start(data_pins[radio], false, SUBGHZ_IDLE_US);
    if(!capture) {
        cc1101_strobe(chip, CC1101_STROBE_SIDLE);
        return false;
    }
    active = radio;
    return true;
}

size_t furi_hal_subghz_async_rx_read(int32_t* timings, size_t max, uint32_t timeout_ms) {
    if(!capture) {
        furi_delay_ms(timeout_ms);
        return 0;
    }
    return furi_hal_pulse_rx_read(capture, timings, max, timeout_ms);
}

void furi_hal_subghz_stop_async_rx(void) {
    furi_hal_subghz_idle();
}

/* Bands where short-range devices may transmit without a licence somewhere in
 * the world. Which of them is legal where you are is for you to check. */
bool furi_hal_subghz_is_tx_allowed(uint32_t frequency_hz) {
    return (frequency_hz >= 304100000 && frequency_hz <= 321950000) ||
           (frequency_hz >= 433050000 && frequency_hz <= 434790000) ||
           (frequency_hz >= 868000000 && frequency_hz <= 868600000) ||
           (frequency_hz >= 902000000 && frequency_hz <= 928000000);
}

bool furi_hal_subghz_tx(uint32_t frequency_hz, const int32_t* timings, size_t count, uint32_t repeat) {
    if(!furi_hal_subghz_is_tx_allowed(frequency_hz) || !timings || count == 0) {
        return false;
    }
    furi_hal_subghz_idle();
    const FuriHalSubGhzRadio radio = radio_for(frequency_hz);
    const Cc1101* chip = &radios[radio];
    const int pin = data_pins[radio];
    /* Carrier off for a 0, full power (about +10 dBm) for a 1. */
    static const uint8_t pa_table[8] = {0x00, 0xC0, 0, 0, 0, 0, 0, 0};
    bool ok = cc1101_load_ook_async(chip) && cc1101_write_reg(chip, CC1101_REG_IOCFG0, CC1101_IOCFG_HIGH_Z) &&
              cc1101_set_pa_table(chip, pa_table);
    if(ok) {
        cc1101_set_frequency(chip, frequency_hz);
        /* The pin must be low (carrier off) before the radio starts to transmit. */
        gpio_set_level(pin, 0);
        gpio_set_direction(pin, GPIO_MODE_OUTPUT);
        ok = cc1101_strobe(chip, CC1101_STROBE_STX);
        furi_delay_ms(2); /* synthesiser calibration and settling */
        ok = ok && furi_hal_pulse_tx(pin, timings, count, repeat, 0, 0);
    }
    cc1101_strobe(chip, CC1101_STROBE_SIDLE);
    gpio_set_direction(pin, GPIO_MODE_INPUT);
    cc1101_write_reg(chip, CC1101_REG_IOCFG0, CC1101_IOCFG_SERIAL_DATA);
    return ok;
}
