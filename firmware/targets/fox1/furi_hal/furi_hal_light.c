#include <furi_hal_light.h>

#include "driver/gpio.h"
#include "furi_hal_resources.h"

void furi_hal_light_set(bool on) {
    gpio_set_level(FOX_PIN_LED_STATUS, on ? 1 : 0);
}
