#include <furi.h>
#include <furi_hal_infrared.h>

#include "driver/gpio.h"
#include "furi_hal_pulse.h"
#include "furi_hal_resources.h"

/* The receiver module removes the carrier and pulls its output LOW while it
 * sees IR, so the capture is inverted. The LED is driven by a transistor from
 * FOX_PIN_IR_TX, active high. */

static FuriHalPulseRx* capture;

bool furi_hal_infrared_rx_start(void) {
    furi_hal_infrared_rx_stop();
    capture = furi_hal_pulse_rx_start(FOX_PIN_IR_RX, true, FURI_HAL_INFRARED_SILENCE_US);
    return capture != NULL;
}

size_t furi_hal_infrared_rx_read(int32_t* timings, size_t max, uint32_t timeout_ms) {
    if(!capture) {
        furi_delay_ms(timeout_ms);
        return 0;
    }
    return furi_hal_pulse_rx_read(capture, timings, max, timeout_ms);
}

void furi_hal_infrared_rx_stop(void) {
    if(capture) {
        furi_hal_pulse_rx_stop(capture);
        capture = NULL;
        gpio_set_direction(FOX_PIN_IR_RX, GPIO_MODE_INPUT);
        gpio_set_pull_mode(FOX_PIN_IR_RX, GPIO_PULLUP_ONLY);
    }
}

bool furi_hal_infrared_tx(const int32_t* timings, size_t count, uint32_t carrier_hz, uint8_t duty_percent) {
    if(!timings || count == 0 || carrier_hz < 20000 || carrier_hz > 60000 || duty_percent == 0 || duty_percent > 50) {
        return false;
    }
    furi_hal_infrared_rx_stop(); /* the receiver would only see our own LED */
    return furi_hal_pulse_tx(FOX_PIN_IR_TX, timings, count, 1, carrier_hz, duty_percent);
}
