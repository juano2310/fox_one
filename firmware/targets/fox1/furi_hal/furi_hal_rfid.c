#include <math.h>

#include <furi.h>
#include <furi_hal_rfid.h>

#include "driver/gpio.h"
#include "furi_hal_pulse.h"
#include "furi_hal_resources.h"

/* EM4095 reader front end on its own 5 V supply. MOD and SHD reach the chip
 * through inverting level shifters, so a HIGH GPIO puts a LOW on the chip:
 *   SHD GPIO high = chip running        (low = shutdown)
 *   MOD GPIO high = field unmodulated   (low = field keyed off, for writing)
 * DEMOD_OUT is the tag's data as a logic signal. */

#define TAG "FuriHalRfid"

#define RFID_STARTUP_MS 60 /* supply ramp, then the antenna loop and receiver settle */
#define RFID_IDLE_US 5000

static FuriHalPulseRx* capture;
static bool field_is_on;

/* Flipper-style capture: a thread drains the RMT capture into a callback. */
static FuriThread* capture_thread;
static volatile bool capture_running;
static FuriHalRfidReadCaptureCallback capture_callback;
static void* capture_context;

static void field_off(void) {
    gpio_set_level(FOX_PIN_RFID_SHD, 0);
    gpio_set_level(FOX_PIN_RFID_MOD, 0);
    gpio_set_level(FOX_PIN_LF_BOOST_EN, 0);
    field_is_on = false;
}

static void field_on(void) {
    if(field_is_on) {
        return;
    }
    gpio_set_level(FOX_PIN_LF_BOOST_EN, 1);
    furi_delay_ms(10);
    gpio_set_level(FOX_PIN_RFID_MOD, 1);
    gpio_set_level(FOX_PIN_RFID_SHD, 1);
    furi_delay_ms(RFID_STARTUP_MS);
    field_is_on = true;
}

static void stop_capture(void) {
    if(capture_thread) {
        capture_running = false;
        furi_thread_join(capture_thread);
        furi_thread_free(capture_thread);
        capture_thread = NULL;
    }
    if(capture) {
        furi_hal_pulse_rx_stop(capture);
        capture = NULL;
        gpio_set_direction(FOX_PIN_RFID_DEMOD, GPIO_MODE_INPUT);
    }
}

/* ---- Flipper's API ---- */

void furi_hal_rfid_init(void) {
    furi_hal_rfid_pins_reset();
}

void furi_hal_rfid_pins_reset(void) {
    stop_capture();
    field_off();
}

void furi_hal_rfid_pin_pull_release(void) {
}

void furi_hal_rfid_pin_pull_pulldown(void) {
}

void furi_hal_rfid_tim_read_start(float freq, float duty_cycle) {
    UNUSED(duty_cycle);
    if(fabsf(freq - 125000.0f) > 2000.0f) {
        FURI_LOG_W(TAG, "The EM4095 runs at 125 kHz; %.0f Hz is not possible", (double)freq);
    }
    field_on();
}

void furi_hal_rfid_tim_read_pause(void) {
    gpio_set_level(FOX_PIN_RFID_MOD, 0);
}

void furi_hal_rfid_tim_read_continue(void) {
    if(field_is_on) {
        gpio_set_level(FOX_PIN_RFID_MOD, 1);
    }
}

void furi_hal_rfid_tim_read_stop(void) {
    field_off();
}

static int32_t capture_worker(void* context) {
    UNUSED(context);
    int32_t timings[64];
    while(capture_running) {
        const size_t count = furi_hal_pulse_rx_read(capture, timings, COUNT_OF(timings), 10);
        for(size_t i = 0; i < count && capture_running; i++) {
            const bool level = timings[i] > 0;
            capture_callback(level, (uint32_t)(level ? timings[i] : -timings[i]), capture_context);
        }
    }
    return 0;
}

void furi_hal_rfid_tim_read_capture_start(FuriHalRfidReadCaptureCallback callback, void* context) {
    furi_check(callback);
    stop_capture();
    capture = furi_hal_pulse_rx_start(FOX_PIN_RFID_DEMOD, false, RFID_IDLE_US);
    furi_check(capture);
    capture_callback = callback;
    capture_context = context;
    capture_running = true;
    capture_thread = furi_thread_alloc_ex("RfidCapture", 3 * 1024, capture_worker, NULL);
    furi_thread_set_priority(capture_thread, FuriThreadPriorityHigh);
    furi_thread_start(capture_thread);
}

void furi_hal_rfid_tim_read_capture_stop(void) {
    stop_capture();
}

void furi_hal_rfid_set_read_period(uint32_t period) {
    UNUSED(period);
}

void furi_hal_rfid_set_read_pulse(uint32_t pulse) {
    UNUSED(pulse);
}

void furi_hal_rfid_field_detect_start(void) {
}

void furi_hal_rfid_field_detect_stop(void) {
}

bool furi_hal_rfid_field_is_present(uint32_t* frequency) {
    if(frequency) {
        *frequency = 0;
    }
    return false;
}

/* ---- Fox One additions ---- */

bool furi_hal_rfid_read_start(void) {
    furi_hal_rfid_read_stop();
    field_on();
    capture = furi_hal_pulse_rx_start(FOX_PIN_RFID_DEMOD, false, RFID_IDLE_US);
    if(!capture) {
        field_off();
        return false;
    }
    return true;
}

size_t furi_hal_rfid_read(int32_t* timings, size_t max, uint32_t timeout_ms) {
    if(!capture || capture_thread) {
        furi_delay_ms(timeout_ms);
        return 0;
    }
    return furi_hal_pulse_rx_read(capture, timings, max, timeout_ms);
}

void furi_hal_rfid_read_stop(void) {
    stop_capture();
    field_off();
}

bool furi_hal_rfid_modulate(const int32_t* timings, size_t count) {
    if(!field_is_on || !timings || count == 0) {
        return false;
    }
    /* The RMT takes MOD over with its output inverted, so the pin idles high
     * (field on) and each negative timing is a gap. It hands MOD back high. */
    const bool ok = furi_hal_pulse_tx_idle_high(FOX_PIN_RFID_MOD, timings, count);
    gpio_set_level(FOX_PIN_RFID_MOD, 1);
    return ok;
}
