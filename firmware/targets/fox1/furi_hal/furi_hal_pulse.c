#include "furi_hal_pulse.h"

#include <stdlib.h>
#include <string.h>

#include <furi.h>

#include "driver/gpio.h"
#include "driver/rmt_rx.h"
#include "driver/rmt_tx.h"
#include "freertos/FreeRTOS.h"
#include "freertos/stream_buffer.h"

#define TAG "FuriHalPulse"

#define RESOLUTION_HZ 1000000 /* one tick is one microsecond */
#define RX_SYMBOLS 96
#define RX_STREAM_TIMINGS 2048
#define RX_GLITCH_NS 2000
#define SYMBOL_DURATION_MAX 32767 /* 15 bits */

struct FuriHalPulseRx {
    rmt_channel_handle_t channel;
    StreamBufferHandle_t stream; /* int32_t timings */
    rmt_receive_config_t config;
    uint32_t idle_us;
    volatile bool armed;
    rmt_symbol_word_t symbols[RX_SYMBOLS];
};

static inline bool push_from_isr(FuriHalPulseRx* rx, int32_t timing, BaseType_t* woken) {
    /* Whole values only: a partial write would shift everything after it. */
    if(xStreamBufferSpacesAvailable(rx->stream) < sizeof(timing)) {
        return false;
    }
    xStreamBufferSendFromISR(rx->stream, &timing, sizeof(timing), woken);
    return true;
}

/* Runs in the RMT interrupt, once per chunk of a burst. */
static bool rx_done(rmt_channel_handle_t channel, const rmt_rx_done_event_data_t* event, void* context) {
    UNUSED(channel);
    FuriHalPulseRx* rx = context;
    BaseType_t woken = pdFALSE;
    for(size_t i = 0; i < event->num_symbols; i++) {
        const rmt_symbol_word_t symbol = event->received_symbols[i];
        if(symbol.duration0 > 0) {
            push_from_isr(rx, symbol.level0 ? (int32_t)symbol.duration0 : -(int32_t)symbol.duration0, &woken);
        }
        if(symbol.duration1 > 0) {
            push_from_isr(rx, symbol.level1 ? (int32_t)symbol.duration1 : -(int32_t)symbol.duration1, &woken);
        }
    }
    if(event->flags.is_last) {
        /* The line went quiet: say so, and let the reader start the next burst. */
        push_from_isr(rx, -(int32_t)rx->idle_us, &woken);
        rx->armed = false;
    }
    return woken == pdTRUE;
}

FuriHalPulseRx* furi_hal_pulse_rx_start(int gpio, bool invert, uint32_t idle_us) {
    furi_check(idle_us > 0 && idle_us <= 32000);
    FuriHalPulseRx* rx = calloc(1, sizeof(FuriHalPulseRx));
    furi_check(rx);
    rx->idle_us = idle_us;
    rx->config.signal_range_min_ns = RX_GLITCH_NS;
    rx->config.signal_range_max_ns = idle_us * 1000;
    rx->config.flags.en_partial_rx = 1; /* bursts longer than the buffer arrive in chunks */

    rmt_rx_channel_config_t channel_config = {
        .gpio_num = gpio,
        .clk_src = RMT_CLK_SRC_DEFAULT,
        .resolution_hz = RESOLUTION_HZ,
        .mem_block_symbols = RX_SYMBOLS,
    };
    channel_config.flags.invert_in = invert ? 1 : 0;
    const rmt_rx_event_callbacks_t callbacks = {.on_recv_done = rx_done};
    rx->stream = xStreamBufferCreate(RX_STREAM_TIMINGS * sizeof(int32_t), sizeof(int32_t));
    if(!rx->stream || rmt_new_rx_channel(&channel_config, &rx->channel) != ESP_OK) {
        FURI_LOG_E(TAG, "No capture channel for GPIO %d", gpio);
        if(rx->stream) {
            vStreamBufferDelete(rx->stream);
        }
        free(rx);
        return NULL;
    }
    furi_check(rmt_rx_register_event_callbacks(rx->channel, &callbacks, rx) == ESP_OK);
    furi_check(rmt_enable(rx->channel) == ESP_OK);
    return rx;
}

size_t furi_hal_pulse_rx_read(FuriHalPulseRx* rx, int32_t* timings, size_t max, uint32_t timeout_ms) {
    furi_check(rx && timings);
    if(!rx->armed) {
        rx->armed = true;
        if(rmt_receive(rx->channel, rx->symbols, sizeof(rx->symbols), &rx->config) != ESP_OK) {
            rx->armed = false;
        }
    }
    const size_t bytes = xStreamBufferReceive(rx->stream, timings, max * sizeof(int32_t), pdMS_TO_TICKS(timeout_ms));
    return bytes / sizeof(int32_t);
}

void furi_hal_pulse_rx_stop(FuriHalPulseRx* rx) {
    if(!rx) {
        return;
    }
    rmt_disable(rx->channel);
    rmt_del_channel(rx->channel);
    vStreamBufferDelete(rx->stream);
    free(rx);
}

/* One level, split so that no piece is longer than a symbol half can hold. */
static size_t count_halves(const int32_t* timings, size_t count) {
    size_t halves = 0;
    for(size_t i = 0; i < count; i++) {
        const uint32_t duration = (uint32_t)(timings[i] < 0 ? -timings[i] : timings[i]);
        halves += (duration + SYMBOL_DURATION_MAX - 1) / SYMBOL_DURATION_MAX;
    }
    return halves;
}

bool furi_hal_pulse_tx(int gpio, const int32_t* timings, size_t count, uint32_t repeat, uint32_t carrier_hz, uint8_t duty_percent) {
    const size_t halves = count_halves(timings, count);
    if(halves == 0 || repeat == 0) {
        return false;
    }
    const size_t symbol_count = (halves + 1) / 2;
    rmt_symbol_word_t* symbols = calloc(symbol_count, sizeof(rmt_symbol_word_t));
    if(!symbols) {
        return false;
    }
    size_t half = 0;
    uint32_t total_us = 0;
    for(size_t i = 0; i < count; i++) {
        uint32_t duration = (uint32_t)(timings[i] < 0 ? -timings[i] : timings[i]);
        const unsigned level = timings[i] > 0 ? 1 : 0;
        total_us += duration;
        while(duration > 0) {
            const uint32_t piece = duration > SYMBOL_DURATION_MAX ? SYMBOL_DURATION_MAX : duration;
            rmt_symbol_word_t* symbol = &symbols[half / 2];
            if(half % 2 == 0) {
                symbol->duration0 = piece;
                symbol->level0 = level;
            } else {
                symbol->duration1 = piece;
                symbol->level1 = level;
            }
            half++;
            duration -= piece;
        }
    }
    /* An odd count leaves the last half at duration 0, which is the driver's end mark. */

    rmt_channel_handle_t channel = NULL;
    rmt_encoder_handle_t encoder = NULL;
    const rmt_tx_channel_config_t channel_config = {
        .gpio_num = gpio,
        .clk_src = RMT_CLK_SRC_DEFAULT,
        .resolution_hz = RESOLUTION_HZ,
        .mem_block_symbols = 48,
        .trans_queue_depth = 1,
    };
    const rmt_copy_encoder_config_t encoder_config = {};
    bool ok = rmt_new_tx_channel(&channel_config, &channel) == ESP_OK;
    ok = ok && rmt_new_copy_encoder(&encoder_config, &encoder) == ESP_OK;
    if(ok && carrier_hz > 0) {
        const rmt_carrier_config_t carrier = {.frequency_hz = carrier_hz, .duty_cycle = (float)duty_percent / 100.0f};
        ok = rmt_apply_carrier(channel, &carrier) == ESP_OK;
    }
    ok = ok && rmt_enable(channel) == ESP_OK;
    const rmt_transmit_config_t transmit_config = {.loop_count = 0};
    for(uint32_t i = 0; ok && i < repeat; i++) {
        ok = rmt_transmit(channel, encoder, symbols, symbol_count * sizeof(rmt_symbol_word_t), &transmit_config) == ESP_OK &&
             rmt_tx_wait_all_done(channel, (int)(total_us / 1000 + 500)) == ESP_OK;
    }
    if(channel) {
        rmt_disable(channel);
        rmt_del_channel(channel);
    }
    if(encoder) {
        rmt_del_encoder(encoder);
    }
    free(symbols);
    /* Deleting the channel floats the pin: park it low. */
    gpio_set_direction(gpio, GPIO_MODE_OUTPUT);
    gpio_set_level(gpio, 0);
    if(!ok) {
        FURI_LOG_E(TAG, "Playback on GPIO %d failed", gpio);
    }
    return ok;
}
