#include <furi.h>
#include <furi_hal_bus.h>
#include <furi_hal_subghz.h>

#include <drivers/cc1101.h>
#include <subghz/devices/cc1101_configs.h>
#include <subghz/subghz_tx_shaper.h>

#include "driver/gpio.h"
#include "furi_hal_pulse.h"
#include "furi_hal_resources.h"

/* Both CC1101s behind Flipper's single-radio API. Presets go to both radios;
 * set_frequency selects the one that covers the frequency, and rx, tx, RSSI,
 * packets and async modes use the selected one. The two radios share the SPI
 * bus (furi_hal_spi_trx takes the bus lock per transfer). */

#define TAG "FuriHalSubGhz"

#define CC1101_CRYSTAL_HZ 26000000
#define STATE_TIMEOUT_US 10000 /* Flipper waits as long for a state change */

static bool radio_transfer(void* bus, const uint8_t* tx, uint8_t* rx, size_t length) {
    return furi_hal_spi_trx((FuriHalSpiDevice)(uintptr_t)bus, tx, rx, length);
}

static const Cc1101 radios[FuriHalSubGhzRadioCount] = {
    [FuriHalSubGhzRadio433] =
        {.transfer = radio_transfer, .bus = (void*)(uintptr_t)FuriHalSpiDeviceSubGhz433, .crystal_hz = CC1101_CRYSTAL_HZ},
    [FuriHalSubGhzRadio915] =
        {.transfer = radio_transfer, .bus = (void*)(uintptr_t)FuriHalSpiDeviceSubGhz915, .crystal_hz = CC1101_CRYSTAL_HZ},
};

/* Each radio's GDO0: demodulated data out while receiving, data in while sending. */
static const int data_pins[FuriHalSubGhzRadioCount] = {
    [FuriHalSubGhzRadio433] = FOX_PIN_CC1101_433_GDO0,
    [FuriHalSubGhzRadio915] = FOX_PIN_CC1101_915_GDO0,
};

typedef enum {
    SubGhzStateIdle,
    SubGhzStateAsyncRx,
    SubGhzStateAsyncTx,
    SubGhzStateCapture,
} SubGhzState;

static struct {
    SubGhzState state;
    FuriHalSubGhzRadio selected;
    bool tx_allowed; /* for the frequency set last */
    bool initialised;
    uint8_t iocfg0; /* GDO0 function from the preset loaded last */

    /* Async RX: the RMT capture, drained by a thread into the callback. */
    FuriHalPulseRx* capture;
    FuriThread* rx_thread;
    volatile bool rx_running;
    FuriHalSubGhzCaptureCallback rx_callback;
    void* rx_context;

    /* Async TX */
    FuriHalPulseTxStream* stream;
    SubGhzTxShaper shaper;
} subghz = {
    .state = SubGhzStateIdle,
    .selected = FuriHalSubGhzRadio433,
    .iocfg0 = CC1101IocfgHighImpedance,
};

/* A gap longer than this ends a captured burst. Princeton's own gap is about 12 ms. */
#define SUBGHZ_IDLE_US 30000

/* The CC1101 tunes 300-348, 387-464 and 779-928 MHz (Flipper's bounds, which
 * allow for the synthesiser's rounding). */
static bool band_low(uint32_t hz) {
    return (hz >= 299999755 && hz <= 348000335) || (hz >= 386999938 && hz <= 464000000);
}

static bool band_high(uint32_t hz) {
    return hz >= 778999847 && hz <= 928000000;
}

static FuriHalSubGhzRadio radio_for(uint32_t frequency_hz) {
    return band_low(frequency_hz) ? FuriHalSubGhzRadio433 : FuriHalSubGhzRadio915;
}

static const Cc1101* selected_chip(void) {
    return &radios[subghz.selected];
}

static bool wait_marcstate(const Cc1101* chip, uint8_t state) {
    for(uint32_t waited = 0; waited < STATE_TIMEOUT_US; waited += 10) {
        if(cc1101_get_marcstate(chip) == state) {
            return true;
        }
        furi_delay_us(10);
    }
    FURI_LOG_W(TAG, "Radio stuck in state 0x%02X waiting for 0x%02X", cc1101_get_marcstate(chip), state);
    return false;
}

static void each_radio_strobe(uint8_t strobe) {
    for(size_t i = 0; i < FuriHalSubGhzRadioCount; i++) {
        cc1101_strobe(&radios[i], strobe);
    }
}

/* ---- Flipper's API ---- */

void furi_hal_subghz_set_async_mirror_pin(const GpioPin* pin) {
    UNUSED(pin);
}

const GpioPin* furi_hal_subghz_get_data_gpio(void) {
    return NULL;
}

void furi_hal_subghz_init(void) {
    if(subghz.initialised) {
        return;
    }
    subghz.initialised = true;
    for(size_t i = 0; i < FuriHalSubGhzRadioCount; i++) {
        uint8_t partnum = 0;
        uint8_t version = 0;
        if(cc1101_probe(&radios[i], &partnum, &version)) {
            cc1101_write_reg(&radios[i], CC1101_IOCFG0, CC1101IocfgHighImpedance);
            cc1101_strobe(&radios[i], CC1101_STROBE_SPWD);
            FURI_LOG_I(TAG, "Radio %s: CC1101 version 0x%02X", i == 0 ? "433" : "915", version);
        } else {
            FURI_LOG_E(TAG, "Radio %s does not answer", i == 0 ? "433" : "915");
        }
    }
}

void furi_hal_subghz_sleep(void) {
    furi_hal_subghz_idle();
    for(size_t i = 0; i < FuriHalSubGhzRadioCount; i++) {
        cc1101_write_reg(&radios[i], CC1101_IOCFG0, CC1101IocfgHighImpedance);
        cc1101_strobe(&radios[i], CC1101_STROBE_SPWD);
    }
}

void furi_hal_subghz_dump_state(void) {
    for(size_t i = 0; i < FuriHalSubGhzRadioCount; i++) {
        uint8_t partnum = 0;
        uint8_t version = 0;
        cc1101_read_status(&radios[i], CC1101_STATUS_PARTNUM, &partnum);
        cc1101_read_status(&radios[i], CC1101_STATUS_VERSION, &version);
        FURI_LOG_I(TAG, "Radio %s: chip %d, version %d", i == 0 ? "433" : "915", partnum, version);
    }
}

static void remember_iocfg0(const uint8_t* pairs) {
    for(size_t i = 0; pairs[i] != 0; i += 2) {
        if(pairs[i] == CC1101_IOCFG0) {
            subghz.iocfg0 = pairs[i + 1];
        }
    }
}

void furi_hal_subghz_load_custom_preset(const uint8_t* preset_data) {
    furi_check(preset_data);
    furi_hal_subghz_reset();
    for(size_t i = 0; i < FuriHalSubGhzRadioCount; i++) {
        cc1101_load_preset(&radios[i], preset_data);
    }
    remember_iocfg0(preset_data);
}

void furi_hal_subghz_load_registers(const uint8_t* data) {
    furi_check(data);
    furi_hal_subghz_reset();
    for(size_t i = 0; i < FuriHalSubGhzRadioCount; i++) {
        cc1101_load_registers(&radios[i], data);
    }
    remember_iocfg0(data);
}

void furi_hal_subghz_load_patable(const uint8_t data[8]) {
    furi_check(data);
    for(size_t i = 0; i < FuriHalSubGhzRadioCount; i++) {
        cc1101_set_pa_table(&radios[i], data);
    }
}

void furi_hal_subghz_write_packet(const uint8_t* data, uint8_t size) {
    furi_check(data);
    furi_check(size);
    const Cc1101* chip = selected_chip();
    cc1101_flush_tx(chip);
    cc1101_write_packet(chip, data, size);
}

bool furi_hal_subghz_rx_pipe_not_empty(void) {
    return cc1101_get_rx_bytes(selected_chip(), NULL) > 0;
}

bool furi_hal_subghz_is_rx_data_crc_valid(void) {
    uint8_t lqi = 0;
    cc1101_read_status(selected_chip(), CC1101_STATUS_LQI, &lqi);
    return (lqi & 0x80) != 0;
}

void furi_hal_subghz_read_packet(uint8_t* data, uint8_t* size) {
    furi_check(data);
    furi_check(size);
    cc1101_read_packet(selected_chip(), data, size);
}

void furi_hal_subghz_flush_rx(void) {
    cc1101_flush_rx(selected_chip());
}

void furi_hal_subghz_flush_tx(void) {
    cc1101_flush_tx(selected_chip());
}

void furi_hal_subghz_shutdown(void) {
    each_radio_strobe(CC1101_STROBE_SPWD);
}

void furi_hal_subghz_reset(void) {
    for(size_t i = 0; i < FuriHalSubGhzRadioCount; i++) {
        cc1101_strobe(&radios[i], CC1101_STROBE_SIDLE);
        cc1101_reset(&radios[i]);
        /* After reset GDO0 outputs a clock; quiet it. */
        cc1101_write_reg(&radios[i], CC1101_IOCFG0, CC1101IocfgHighImpedance);
    }
    subghz.iocfg0 = CC1101IocfgHighImpedance;
}

void furi_hal_subghz_idle(void) {
    each_radio_strobe(CC1101_STROBE_SIDLE);
    wait_marcstate(selected_chip(), CC1101_MARCSTATE_IDLE);
}

void furi_hal_subghz_rx(void) {
    const Cc1101* chip = selected_chip();
    cc1101_strobe(chip, CC1101_STROBE_SRX);
    wait_marcstate(chip, CC1101_MARCSTATE_RX);
}

bool furi_hal_subghz_tx(void) {
    if(!subghz.tx_allowed) {
        return false;
    }
    const Cc1101* chip = selected_chip();
    cc1101_strobe(chip, CC1101_STROBE_STX);
    wait_marcstate(chip, CC1101_MARCSTATE_TX);
    return true;
}

float furi_hal_subghz_get_rssi(void) {
    uint8_t raw = 0x80; /* -138 dBm, the floor */
    cc1101_read_status(selected_chip(), CC1101_STATUS_RSSI, &raw);
    return cc1101_rssi_to_dbm_float(raw);
}

uint8_t furi_hal_subghz_get_lqi(void) {
    uint8_t lqi = 0;
    cc1101_read_status(selected_chip(), CC1101_STATUS_LQI, &lqi);
    return lqi & 0x7F;
}

bool furi_hal_subghz_is_frequency_valid(uint32_t value) {
    return band_low(value) || band_high(value);
}

uint32_t furi_hal_subghz_set_frequency_and_path(uint32_t value) {
    if(!furi_hal_subghz_is_frequency_valid(value)) {
        furi_crash("SubGhz: Incorrect frequency during set.");
    }
    return furi_hal_subghz_set_frequency(value);
}

uint32_t furi_hal_subghz_set_frequency(uint32_t value) {
    const FuriHalSubGhzRadio radio = radio_for(value);
    if(radio != subghz.selected) {
        /* The other radio keeps its registers but stops listening or sending. */
        cc1101_strobe(&radios[subghz.selected], CC1101_STROBE_SIDLE);
        subghz.selected = radio;
    }
    subghz.tx_allowed = furi_hal_subghz_is_tx_allowed(value);
    const Cc1101* chip = selected_chip();
    cc1101_strobe(chip, CC1101_STROBE_SIDLE);
    const uint32_t real = cc1101_set_frequency(chip, value);
    cc1101_strobe(chip, CC1101_STROBE_SCAL);
    wait_marcstate(chip, CC1101_MARCSTATE_IDLE);
    return real;
}

void furi_hal_subghz_set_path(FuriHalSubGhzPath path) {
    UNUSED(path);
}

/* ---- Async RX: RMT capture of GDO0, delivered from a thread ---- */

static int32_t async_rx_thread(void* context) {
    UNUSED(context);
    int32_t timings[64];
    while(subghz.rx_running) {
        const size_t count = furi_hal_pulse_rx_read(subghz.capture, timings, COUNT_OF(timings), 10);
        for(size_t i = 0; i < count && subghz.rx_running; i++) {
            const bool level = timings[i] > 0;
            subghz.rx_callback(level, (uint32_t)(level ? timings[i] : -timings[i]), subghz.rx_context);
        }
    }
    return 0;
}

void furi_hal_subghz_start_async_rx(FuriHalSubGhzCaptureCallback callback, void* context) {
    furi_check(subghz.state == SubGhzStateIdle);
    furi_check(callback);
    subghz.rx_callback = callback;
    subghz.rx_context = context;
    subghz.capture = furi_hal_pulse_rx_start(data_pins[subghz.selected], false, SUBGHZ_IDLE_US);
    furi_check(subghz.capture); /* Flipper has no way to report this either */
    subghz.state = SubGhzStateAsyncRx;
    subghz.rx_running = true;
    subghz.rx_thread = furi_thread_alloc_ex("SubGhzAsyncRx", 3 * 1024, async_rx_thread, NULL);
    furi_thread_set_priority(subghz.rx_thread, FuriThreadPriorityHigh);
    furi_thread_start(subghz.rx_thread);
    furi_hal_subghz_rx();
}

void furi_hal_subghz_stop_async_rx(void) {
    furi_check(subghz.state == SubGhzStateAsyncRx);
    subghz.rx_running = false;
    furi_thread_join(subghz.rx_thread);
    furi_thread_free(subghz.rx_thread);
    subghz.rx_thread = NULL;
    furi_hal_subghz_idle();
    furi_hal_pulse_rx_stop(subghz.capture);
    subghz.capture = NULL;
    gpio_set_direction(data_pins[subghz.selected], GPIO_MODE_INPUT);
    subghz.state = SubGhzStateIdle;
}

/* ---- Async TX: the callback's levels, streamed through the RMT onto GDO0 ---- */

static bool async_tx_yield(void* context, bool* level, uint32_t* duration) {
    UNUSED(context);
    return subghz_tx_shaper_next(&subghz.shaper, level, duration);
}

bool furi_hal_subghz_start_async_tx(FuriHalSubGhzAsyncTxCallback callback, void* context) {
    furi_check(subghz.state == SubGhzStateIdle);
    furi_check(callback);
    if(!subghz.tx_allowed) {
        return false;
    }
    const Cc1101* chip = selected_chip();
    const int pin = data_pins[subghz.selected];
    /* GDO0 is the radio's data input while transmitting; the ESP32 drives it,
     * so the radio's output driver is switched off first. Low = carrier off. */
    cc1101_write_reg(chip, CC1101_IOCFG0, CC1101IocfgHighImpedance);
    gpio_set_level(pin, 0);
    gpio_set_direction(pin, GPIO_MODE_OUTPUT);
    if(!furi_hal_subghz_tx()) {
        gpio_set_direction(pin, GPIO_MODE_INPUT);
        cc1101_write_reg(chip, CC1101_IOCFG0, subghz.iocfg0);
        return false;
    }
    subghz_tx_shaper_init(&subghz.shaper, (SubGhzTxShaperYield)callback, context);
    subghz.state = SubGhzStateAsyncTx;
    subghz.stream = furi_hal_pulse_tx_stream_start(pin, async_tx_yield, NULL);
    if(!subghz.stream) {
        FURI_LOG_E(TAG, "No RMT channel for async TX");
    }
    return true;
}

bool furi_hal_subghz_is_async_tx_complete(void) {
    return subghz.state == SubGhzStateAsyncTx && (!subghz.stream || furi_hal_pulse_tx_stream_is_done(subghz.stream));
}

void furi_hal_subghz_stop_async_tx(void) {
    furi_check(subghz.state == SubGhzStateAsyncTx);
    furi_hal_pulse_tx_stream_stop(subghz.stream); /* leaves the pin low: carrier off */
    subghz.stream = NULL;
    furi_hal_subghz_idle();
    const int pin = data_pins[subghz.selected];
    gpio_set_direction(pin, GPIO_MODE_INPUT);
    cc1101_write_reg(selected_chip(), CC1101_IOCFG0, subghz.iocfg0);
    const uint64_t total = subghz.shaper.high_us + subghz.shaper.low_us;
    FURI_LOG_D(TAG, "Async TX: on %llu us, off %llu us, duty %u%%", (unsigned long long)subghz.shaper.high_us,
        (unsigned long long)subghz.shaper.low_us, total ? (unsigned)(100 * subghz.shaper.high_us / total) : 0);
    subghz.state = SubGhzStateIdle;
}

/* ---- Fox One additions ---- */

bool furi_hal_subghz_probe(FuriHalSubGhzRadio radio, uint8_t* partnum, uint8_t* version) {
    furi_check(radio < FuriHalSubGhzRadioCount);
    return cc1101_probe(&radios[radio], partnum, version);
}

FuriHalSubGhzRadio furi_hal_subghz_get_radio(void) {
    return subghz.selected;
}

/* Bands where short-range devices may transmit without a licence somewhere in
 * the world. Which of them is legal where you are is for you to check. */
bool furi_hal_subghz_is_tx_allowed(uint32_t frequency_hz) {
    return (frequency_hz >= 304100000 && frequency_hz <= 321950000) ||
           (frequency_hz >= 433050000 && frequency_hz <= 434790000) ||
           (frequency_hz >= 868000000 && frequency_hz <= 868600000) ||
           (frequency_hz >= 902000000 && frequency_hz <= 928000000);
}

bool furi_hal_subghz_capture_start(uint32_t frequency_hz) {
    if(!furi_hal_subghz_is_frequency_valid(frequency_hz)) {
        return false;
    }
    furi_hal_subghz_capture_stop();
    furi_check(subghz.state == SubGhzStateIdle);
    furi_hal_subghz_load_custom_preset(subghz_device_cc1101_preset_ook_650khz_async_regs);
    furi_hal_subghz_set_frequency(frequency_hz);
    subghz.capture = furi_hal_pulse_rx_start(data_pins[subghz.selected], false, SUBGHZ_IDLE_US);
    if(!subghz.capture) {
        return false;
    }
    furi_hal_subghz_rx();
    subghz.state = SubGhzStateCapture;
    return true;
}

size_t furi_hal_subghz_capture_read(int32_t* timings, size_t max, uint32_t timeout_ms) {
    if(subghz.state != SubGhzStateCapture) {
        furi_delay_ms(timeout_ms);
        return 0;
    }
    return furi_hal_pulse_rx_read(subghz.capture, timings, max, timeout_ms);
}

void furi_hal_subghz_capture_stop(void) {
    if(subghz.state != SubGhzStateCapture) {
        return;
    }
    furi_hal_subghz_idle();
    furi_hal_pulse_rx_stop(subghz.capture);
    subghz.capture = NULL;
    gpio_set_direction(data_pins[subghz.selected], GPIO_MODE_INPUT);
    subghz.state = SubGhzStateIdle;
}

bool furi_hal_subghz_tx_timings(uint32_t frequency_hz, const int32_t* timings, size_t count, uint32_t repeat) {
    if(!furi_hal_subghz_is_tx_allowed(frequency_hz) || !timings || count == 0) {
        return false;
    }
    furi_hal_subghz_capture_stop();
    if(subghz.state != SubGhzStateIdle) {
        return false;
    }
    furi_hal_subghz_load_custom_preset(subghz_device_cc1101_preset_ook_650khz_async_regs);
    furi_hal_subghz_set_frequency(frequency_hz);
    const Cc1101* chip = selected_chip();
    const int pin = data_pins[subghz.selected];
    cc1101_write_reg(chip, CC1101_IOCFG0, CC1101IocfgHighImpedance);
    /* The pin must be low (carrier off) before the radio starts to transmit. */
    gpio_set_level(pin, 0);
    gpio_set_direction(pin, GPIO_MODE_OUTPUT);
    bool ok = furi_hal_subghz_tx();
    ok = ok && furi_hal_pulse_tx(pin, timings, count, repeat, 0, 0);
    furi_hal_subghz_idle();
    gpio_set_direction(pin, GPIO_MODE_INPUT);
    cc1101_write_reg(chip, CC1101_IOCFG0, subghz.iocfg0);
    return ok;
}
