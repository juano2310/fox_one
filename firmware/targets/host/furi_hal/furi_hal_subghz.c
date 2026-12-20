#include <furi.h>
#include <furi_hal_subghz.h>

#include <subghz/subghz_key.h>

/* Two pretend CC1101s. The RSSI is a noise floor with a burst every few
 * seconds, so the meter in the Sub-GHz app has something to show. */

static bool receiving;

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

bool furi_hal_subghz_is_frequency_valid(uint32_t frequency_hz) {
    return (frequency_hz >= 300000000 && frequency_hz <= 348000000) ||
           (frequency_hz >= 387000000 && frequency_hz <= 464000000) ||
           (frequency_hz >= 779000000 && frequency_hz <= 928000000);
}

bool furi_hal_subghz_rx(uint32_t frequency_hz) {
    receiving = furi_hal_subghz_is_frequency_valid(frequency_hz);
    return receiving;
}

int16_t furi_hal_subghz_get_rssi(void) {
    if(!receiving) {
        return -128;
    }
    const uint32_t now = furi_get_tick();
    const bool burst = (now % 4000) < 600;
    return (int16_t)((burst ? -48 : -97) + (int16_t)(now % 5));
}

void furi_hal_subghz_idle(void) {
    receiving = false;
}

/* ---- asynchronous capture and playback ----
 * At 433.92 MHz a remote "is pressed" 0.8 s after capture starts and keeps
 * sending the Princeton key 0x95D5D4. Other frequencies give only noise.
 * What would be transmitted is decoded again and written to the log. */

#define SIM_REMOTE_HZ 433920000u
#define SIM_REMOTE_DELAY_MS 800u

static bool capturing;
static uint32_t capture_frequency;
static uint32_t capture_started;
static uint32_t noise_state = 12345;

bool furi_hal_subghz_start_async_rx(uint32_t frequency_hz) {
    if(!furi_hal_subghz_rx(frequency_hz)) {
        return false;
    }
    capturing = true;
    capture_frequency = frequency_hz;
    capture_started = furi_get_tick();
    return true;
}

size_t furi_hal_subghz_async_rx_read(int32_t* timings, size_t max, uint32_t timeout_ms) {
    if(!capturing || !receiving) {
        furi_delay_ms(timeout_ms);
        return 0;
    }
    furi_delay_ms(timeout_ms < 20 ? timeout_ms : 20);
    const SubGhzKey key = {.protocol = SUBGHZ_PROTOCOL_PRINCETON, .key = 0x95D5D4, .bits = 24, .te = 400};
    if(capture_frequency == SIM_REMOTE_HZ && furi_get_tick() - capture_started >= SIM_REMOTE_DELAY_MS &&
       max >= subghz_key_frame_size(&key)) {
        return subghz_key_encode(&key, timings, max);
    }
    /* Receiver noise: short random pulses. */
    size_t count = max < 40 ? max : 40;
    for(size_t i = 0; i < count; i++) {
        noise_state = noise_state * 1103515245u + 12345u;
        const int32_t duration = 30 + (int32_t)((noise_state >> 16) % 900);
        timings[i] = (i % 2 == 0) ? duration : -duration;
    }
    return count;
}

void furi_hal_subghz_stop_async_rx(void) {
    capturing = false;
    furi_hal_subghz_idle();
}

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
    furi_hal_subghz_stop_async_rx();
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
        FURI_LOG_I("FuriHalSubGhz", "TX %lu Hz: %s key=%06llX bits=%u te=%lu x%lu", (unsigned long)frequency_hz, key.protocol,
            (unsigned long long)key.key, key.bits, (unsigned long)key.te, (unsigned long)repeat);
    } else {
        FURI_LOG_I("FuriHalSubGhz", "TX %lu Hz: %u timings x%lu", (unsigned long)frequency_hz, (unsigned)count, (unsigned long)repeat);
    }
    furi_delay_ms(total_us / 1000); /* as long as the real thing takes */
    return true;
}
