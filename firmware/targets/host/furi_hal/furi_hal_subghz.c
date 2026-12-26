#include <stdio.h>
#include <string.h>

#include <furi.h>
#include <furi_hal_subghz.h>

#include <drivers/cc1101.h>
#include <subghz/devices/cc1101_configs.h>
#include <subghz/subghz_key.h>
#include <subghz/subghz_tx_shaper.h>

/* Two pretend CC1101s behind Flipper's API.
 * - RSSI: a noise floor with a burst every few seconds while receiving.
 * - Async capture: at 433.92 MHz a remote "is pressed" 0.8 s after capture
 *   starts and keeps sending the Princeton key 0x95D5D4; elsewhere, noise.
 * - Packets loop back: what is sent is what the next receive finds.
 * - What is transmitted is decoded again where possible and logged. */

#define TAG "FuriHalSubGhz"

#define SIM_REMOTE_HZ 433920000u
#define SIM_REMOTE_DELAY_MS 800u

typedef enum {
    SimIdle,
    SimRx,
    SimTx,
    SimSleep,
} SimMode;

static struct {
    SimMode mode;
    FuriHalSubGhzRadio selected;
    uint32_t frequency;
    bool tx_allowed;
    const char* preset; /* name for the log */
    uint8_t iocfg0;
    uint8_t pa_table[8];

    /* packet loopback */
    uint8_t tx_fifo[CC1101_FIFO_SIZE];
    uint8_t tx_size;
    uint8_t rx_fifo[CC1101_FIFO_SIZE];
    uint8_t rx_size;

    /* capture (built-in app) and async RX */
    bool capturing;
    uint32_t capture_started;
    uint32_t noise_state;
    FuriThread* rx_thread;
    volatile bool rx_running;
    FuriHalSubGhzCaptureCallback rx_callback;
    void* rx_context;

    /* async TX */
    FuriThread* tx_thread;
    volatile bool tx_running;
    volatile bool tx_complete;
    SubGhzTxShaper shaper;
} sim = {
    .mode = SimIdle,
    .selected = FuriHalSubGhzRadio433,
    .preset = "default",
    .noise_state = 12345,
};

static bool band_low(uint32_t hz) {
    return (hz >= 299999755 && hz <= 348000335) || (hz >= 386999938 && hz <= 464000000);
}

static bool band_high(uint32_t hz) {
    return hz >= 778999847 && hz <= 928000000;
}

static const char* radio_name(void) {
    return sim.selected == FuriHalSubGhzRadio433 ? "433" : "915";
}

static void log_hex(const char* what, const uint8_t* data, size_t size) {
    char text[3 * CC1101_FIFO_SIZE + 1] = "";
    for(size_t i = 0; i < size && i < CC1101_FIFO_SIZE; i++) {
        snprintf(text + 3 * i, 4, "%02X ", data[i]);
    }
    FURI_LOG_I(TAG, "%s %u bytes: %s", what, (unsigned)size, text);
}

/* ---- Flipper's API ---- */

void furi_hal_subghz_set_async_mirror_pin(const GpioPin* pin) {
    UNUSED(pin);
}

const GpioPin* furi_hal_subghz_get_data_gpio(void) {
    return NULL;
}

void furi_hal_subghz_init(void) {
    sim.mode = SimSleep;
}

void furi_hal_subghz_sleep(void) {
    sim.mode = SimSleep;
    FURI_LOG_I(TAG, "Sleep");
}

void furi_hal_subghz_dump_state(void) {
    FURI_LOG_I(TAG, "Radio 433: chip 0, version 20; radio 915: chip 0, version 20");
}

static const char* preset_name(const uint8_t* data) {
    static const struct {
        const uint8_t* regs;
        const char* name;
    } known[] = {
        {subghz_device_cc1101_preset_ook_270khz_async_regs, "Ook270Async"},
        {subghz_device_cc1101_preset_ook_650khz_async_regs, "Ook650Async"},
        {subghz_device_cc1101_preset_2fsk_dev2_38khz_async_regs, "2FSKDev238Async"},
        {subghz_device_cc1101_preset_2fsk_dev12khz_async_regs, "2FSKDev12KAsync"},
        {subghz_device_cc1101_preset_2fsk_dev47_6khz_async_regs, "2FSKDev476Async"},
        {subghz_device_cc1101_preset_msk_99_97kb_async_regs, "MSK99_97KbAsync"},
        {subghz_device_cc1101_preset_gfsk_9_99kb_async_regs, "GFSK9_99KbAsync"},
    };
    for(size_t i = 0; i < COUNT_OF(known); i++) {
        if(known[i].regs == data) {
            return known[i].name;
        }
    }
    return "custom";
}

static void take_registers(const uint8_t* data) {
    for(size_t i = 0; data[i] != 0; i += 2) {
        if(data[i] == CC1101_IOCFG0) {
            sim.iocfg0 = data[i + 1];
        }
    }
}

void furi_hal_subghz_load_custom_preset(const uint8_t* preset_data) {
    furi_check(preset_data);
    furi_hal_subghz_reset();
    take_registers(preset_data);
    memcpy(sim.pa_table, cc1101_preset_pa_table(preset_data), sizeof(sim.pa_table));
    sim.preset = preset_name(preset_data);
    FURI_LOG_I(TAG, "Preset %s: %u registers, PATABLE %02X %02X", sim.preset,
        (unsigned)cc1101_preset_register_count(preset_data), sim.pa_table[0], sim.pa_table[1]);
}

void furi_hal_subghz_load_registers(const uint8_t* data) {
    furi_check(data);
    furi_hal_subghz_reset();
    take_registers(data);
    sim.preset = "custom";
    FURI_LOG_I(TAG, "Registers: %u", (unsigned)cc1101_preset_register_count(data));
}

void furi_hal_subghz_load_patable(const uint8_t data[8]) {
    memcpy(sim.pa_table, data, sizeof(sim.pa_table));
}

void furi_hal_subghz_write_packet(const uint8_t* data, uint8_t size) {
    furi_check(data && size && size < CC1101_FIFO_SIZE);
    memcpy(sim.tx_fifo, data, size);
    sim.tx_size = size;
}

bool furi_hal_subghz_rx_pipe_not_empty(void) {
    return sim.mode == SimRx && sim.rx_size > 0;
}

bool furi_hal_subghz_is_rx_data_crc_valid(void) {
    return true;
}

void furi_hal_subghz_read_packet(uint8_t* data, uint8_t* size) {
    furi_check(data && size);
    memcpy(data, sim.rx_fifo, sim.rx_size);
    *size = sim.rx_size;
    sim.rx_size = 0;
    log_hex("RX packet", data, *size);
}

void furi_hal_subghz_flush_rx(void) {
    sim.rx_size = 0;
}

void furi_hal_subghz_flush_tx(void) {
    sim.tx_size = 0;
}

void furi_hal_subghz_shutdown(void) {
    sim.mode = SimSleep;
}

void furi_hal_subghz_reset(void) {
    sim.mode = SimIdle;
    sim.iocfg0 = CC1101IocfgHighImpedance;
    memset(sim.pa_table, 0, sizeof(sim.pa_table));
    sim.preset = "default";
}

void furi_hal_subghz_idle(void) {
    sim.mode = SimIdle;
}

void furi_hal_subghz_rx(void) {
    sim.mode = SimRx;
}

bool furi_hal_subghz_tx(void) {
    if(!sim.tx_allowed) {
        FURI_LOG_I(TAG, "TX refused at %lu Hz", (unsigned long)sim.frequency);
        return false;
    }
    sim.mode = SimTx;
    if(sim.tx_size > 0) {
        /* The packet goes out, and the loopback hands it to the next receive. */
        FURI_LOG_I(TAG, "TX packet at %lu Hz on radio %s (%s)", (unsigned long)sim.frequency, radio_name(), sim.preset);
        log_hex("TX packet", sim.tx_fifo, sim.tx_size);
        memcpy(sim.rx_fifo, sim.tx_fifo, sim.tx_size);
        sim.rx_size = sim.tx_size;
        sim.tx_size = 0;
    }
    return true;
}

float furi_hal_subghz_get_rssi(void) {
    if(sim.mode != SimRx) {
        return -128.0f;
    }
    const uint32_t now = furi_get_tick();
    const bool burst = (now % 4000) < 600;
    return (float)((burst ? -48 : -97) + (int)(now % 5));
}

uint8_t furi_hal_subghz_get_lqi(void) {
    return 4; /* a strong, clean packet */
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
    sim.selected = band_low(value) ? FuriHalSubGhzRadio433 : FuriHalSubGhzRadio915;
    sim.tx_allowed = furi_hal_subghz_is_tx_allowed(value);
    /* The CC1101's 16-bit fraction of 26 MHz. */
    const uint64_t word = (((uint64_t)value << 16) + 13000000u) / 26000000u;
    sim.frequency = (uint32_t)((word * 26000000u) >> 16);
    FURI_LOG_I(TAG, "Frequency %lu Hz on radio %s", (unsigned long)sim.frequency, radio_name());
    return sim.frequency;
}

void furi_hal_subghz_set_path(FuriHalSubGhzPath path) {
    UNUSED(path);
}

/* What the pretend air carries at the tuned frequency: a frame of the remote
 * when it is "pressed", otherwise receiver noise. */
static size_t sim_air(int32_t* timings, size_t max) {
    const SubGhzKey key = {.protocol = SUBGHZ_PROTOCOL_PRINCETON, .key = 0x95D5D4, .bits = 24, .te = 400};
    const bool at_remote = sim.frequency > SIM_REMOTE_HZ - 1000 && sim.frequency < SIM_REMOTE_HZ + 1000;
    if(at_remote && furi_get_tick() - sim.capture_started >= SIM_REMOTE_DELAY_MS &&
       max >= subghz_key_frame_size(&key)) {
        return subghz_key_encode(&key, timings, max);
    }
    const size_t count = max < 40 ? max : 40;
    for(size_t i = 0; i < count; i++) {
        sim.noise_state = sim.noise_state * 1103515245u + 12345u;
        const int32_t duration = 30 + (int32_t)((sim.noise_state >> 16) % 900);
        timings[i] = (i % 2 == 0) ? duration : -duration;
    }
    return count;
}

static int32_t async_rx_thread(void* context) {
    UNUSED(context);
    int32_t timings[64];
    while(sim.rx_running) {
        furi_delay_ms(20);
        const size_t count = sim_air(timings, COUNT_OF(timings));
        for(size_t i = 0; i < count && sim.rx_running; i++) {
            const bool level = timings[i] > 0;
            sim.rx_callback(level, (uint32_t)(level ? timings[i] : -timings[i]), sim.rx_context);
        }
    }
    return 0;
}

void furi_hal_subghz_start_async_rx(FuriHalSubGhzCaptureCallback callback, void* context) {
    furi_check(callback);
    furi_check(!sim.rx_running && !sim.tx_running);
    sim.rx_callback = callback;
    sim.rx_context = context;
    sim.capture_started = furi_get_tick();
    sim.rx_running = true;
    sim.mode = SimRx;
    FURI_LOG_I(TAG, "Async RX at %lu Hz on radio %s (%s)", (unsigned long)sim.frequency, radio_name(), sim.preset);
    sim.rx_thread = furi_thread_alloc_ex("SubGhzAsyncRx", 4 * 1024, async_rx_thread, NULL);
    furi_thread_start(sim.rx_thread);
}

void furi_hal_subghz_stop_async_rx(void) {
    furi_check(sim.rx_running);
    sim.rx_running = false;
    furi_thread_join(sim.rx_thread);
    furi_thread_free(sim.rx_thread);
    sim.rx_thread = NULL;
    sim.mode = SimIdle;
}

/* Pulls the whole signal through the same shaper as the board, decodes it if
 * it is a Princeton key, and takes as long as the signal would. */
static int32_t async_tx_thread(void* context) {
    UNUSED(context);
    SubGhzPrincetonDecoder decoder;
    SubGhzKey key = {0};
    bool decoded = false;
    size_t levels = 0;
    uint64_t total_us = 0;
    bool level = false;
    uint32_t duration = 0;
    subghz_princeton_decoder_reset(&decoder);
    while(sim.tx_running && subghz_tx_shaper_next(&sim.shaper, &level, &duration)) {
        levels++;
        total_us += duration;
        decoded = subghz_princeton_decoder_feed(&decoder, level, duration, &key) || decoded;
        if(total_us > 60ull * 1000 * 1000) {
            break; /* a callback that never ends; the board would go on */
        }
    }
    if(decoded) {
        FURI_LOG_I(TAG, "Async TX %lu Hz: %s key=%06llX bits=%u te=%lu", (unsigned long)sim.frequency, key.protocol,
            (unsigned long long)key.key, key.bits, (unsigned long)key.te);
    }
    FURI_LOG_I(TAG, "Async TX %lu Hz on radio %s (%s): %u levels, %llu us", (unsigned long)sim.frequency, radio_name(),
        sim.preset, (unsigned)levels, (unsigned long long)total_us);
    const uint32_t wait_ms = (uint32_t)(total_us / 1000);
    for(uint32_t waited = 0; waited < wait_ms && sim.tx_running; waited += 10) {
        furi_delay_ms(10);
    }
    sim.tx_complete = true;
    return 0;
}

bool furi_hal_subghz_start_async_tx(FuriHalSubGhzAsyncTxCallback callback, void* context) {
    furi_check(callback);
    furi_check(!sim.rx_running && !sim.tx_running);
    if(!furi_hal_subghz_tx()) {
        return false;
    }
    subghz_tx_shaper_init(&sim.shaper, (SubGhzTxShaperYield)callback, context);
    sim.tx_complete = false;
    sim.tx_running = true;
    sim.tx_thread = furi_thread_alloc_ex("SubGhzAsyncTx", 4 * 1024, async_tx_thread, NULL);
    furi_thread_start(sim.tx_thread);
    return true;
}

bool furi_hal_subghz_is_async_tx_complete(void) {
    return sim.tx_running && sim.tx_complete;
}

void furi_hal_subghz_stop_async_tx(void) {
    furi_check(sim.tx_running);
    sim.tx_running = false;
    furi_thread_join(sim.tx_thread);
    furi_thread_free(sim.tx_thread);
    sim.tx_thread = NULL;
    sim.mode = SimIdle;
}

/* ---- Fox One additions ---- */

bool furi_hal_subghz_probe(FuriHalSubGhzRadio radio, uint8_t* partnum, uint8_t* version) {
    if(radio >= FuriHalSubGhzRadioCount) {
        return false;
    }
    if(partnum) {
        *partnum = 0x00;
    }
    if(version) {
        *version = 0x14;
    }
    return true;
}

FuriHalSubGhzRadio furi_hal_subghz_get_radio(void) {
    return sim.selected;
}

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
    furi_hal_subghz_load_custom_preset(subghz_device_cc1101_preset_ook_650khz_async_regs);
    furi_hal_subghz_set_frequency(frequency_hz);
    furi_hal_subghz_rx();
    sim.capturing = true;
    sim.capture_started = furi_get_tick();
    return true;
}

size_t furi_hal_subghz_capture_read(int32_t* timings, size_t max, uint32_t timeout_ms) {
    if(!sim.capturing || sim.mode != SimRx) {
        furi_delay_ms(timeout_ms);
        return 0;
    }
    furi_delay_ms(timeout_ms < 20 ? timeout_ms : 20);
    return sim_air(timings, max);
}

void furi_hal_subghz_capture_stop(void) {
    if(sim.capturing) {
        sim.capturing = false;
        sim.mode = SimIdle;
    }
}

bool furi_hal_subghz_tx_timings(uint32_t frequency_hz, const int32_t* timings, size_t count, uint32_t repeat) {
    if(!furi_hal_subghz_is_tx_allowed(frequency_hz) || !timings || count == 0) {
        return false;
    }
    furi_hal_subghz_capture_stop();
    SubGhzPrincetonDecoder decoder;
    SubGhzKey key = {0};
    bool decoded = false;
    uint32_t total_us = 0;
    subghz_princeton_decoder_reset(&decoder);
    for(uint32_t r = 0; r < repeat; r++) {
        for(size_t i = 0; i < count; i++) {
            const bool level = timings[i] > 0;
            const uint32_t duration = (uint32_t)(level ? timings[i] : -timings[i]);
            total_us += duration;
            decoded = subghz_princeton_decoder_feed(&decoder, level, duration, &key) || decoded;
        }
    }
    if(decoded) {
        FURI_LOG_I(TAG, "TX %lu Hz: %s key=%06llX bits=%u te=%lu x%lu", (unsigned long)frequency_hz, key.protocol,
            (unsigned long long)key.key, key.bits, (unsigned long)key.te, (unsigned long)repeat);
    } else {
        FURI_LOG_I(TAG, "TX %lu Hz: %u timings x%lu", (unsigned long)frequency_hz, (unsigned)count, (unsigned long)repeat);
    }
    furi_delay_ms(total_us / 1000); /* as long as the real thing takes */
    return true;
}
