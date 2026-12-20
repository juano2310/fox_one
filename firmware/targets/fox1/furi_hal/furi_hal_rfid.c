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

#define RFID_STARTUP_MS 60 /* supply ramp, then the antenna loop and receiver settle */
#define RFID_IDLE_US 5000

static FuriHalPulseRx* capture;

static void field_off(void) {
    gpio_set_level(FOX_PIN_RFID_SHD, 0);
    gpio_set_level(FOX_PIN_RFID_MOD, 0);
    gpio_set_level(FOX_PIN_LF_BOOST_EN, 0);
}

bool furi_hal_rfid_read_start(void) {
    furi_hal_rfid_read_stop();
    gpio_set_level(FOX_PIN_LF_BOOST_EN, 1);
    furi_delay_ms(10);
    gpio_set_level(FOX_PIN_RFID_MOD, 1);
    gpio_set_level(FOX_PIN_RFID_SHD, 1);
    furi_delay_ms(RFID_STARTUP_MS);
    capture = furi_hal_pulse_rx_start(FOX_PIN_RFID_DEMOD, false, RFID_IDLE_US);
    if(!capture) {
        field_off();
        return false;
    }
    return true;
}

size_t furi_hal_rfid_read(int32_t* timings, size_t max, uint32_t timeout_ms) {
    if(!capture) {
        furi_delay_ms(timeout_ms);
        return 0;
    }
    return furi_hal_pulse_rx_read(capture, timings, max, timeout_ms);
}

void furi_hal_rfid_read_stop(void) {
    if(capture) {
        furi_hal_pulse_rx_stop(capture);
        capture = NULL;
        gpio_set_direction(FOX_PIN_RFID_DEMOD, GPIO_MODE_INPUT);
    }
    field_off();
}
