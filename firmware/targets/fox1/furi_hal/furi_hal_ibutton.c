#include <furi.h>
#include <furi_hal_ibutton.h>

#include "driver/gpio.h"
#include "freertos/FreeRTOS.h"
#include "furi_hal_resources.h"

/* Bit-banged 1-Wire at standard speed. The data line has an external pull-up,
 * so the pin is open drain: writing 1 releases the line. */

static portMUX_TYPE onewire_lock = portMUX_INITIALIZER_UNLOCKED;
static bool onewire_ready;

static void onewire_setup(void) {
    if(onewire_ready) {
        return;
    }
    gpio_set_level(FOX_PIN_IBUTTON, 1);
    const gpio_config_t config = {
        .pin_bit_mask = 1ULL << FOX_PIN_IBUTTON,
        .mode = GPIO_MODE_INPUT_OUTPUT_OD,
        .pull_up_en = GPIO_PULLUP_ENABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    gpio_config(&config);
    gpio_set_level(FOX_PIN_IBUTTON, 1);
    onewire_ready = true;
}

/* Reset pulse; returns true if a device answered with a presence pulse. */
static bool onewire_reset(void) {
    gpio_set_level(FOX_PIN_IBUTTON, 0);
    furi_delay_us(480);
    portENTER_CRITICAL(&onewire_lock);
    gpio_set_level(FOX_PIN_IBUTTON, 1);
    furi_delay_us(70);
    const bool present = gpio_get_level(FOX_PIN_IBUTTON) == 0;
    portEXIT_CRITICAL(&onewire_lock);
    furi_delay_us(410);
    return present;
}

static void onewire_write_bit(bool bit) {
    portENTER_CRITICAL(&onewire_lock);
    gpio_set_level(FOX_PIN_IBUTTON, 0);
    furi_delay_us(bit ? 6 : 60);
    gpio_set_level(FOX_PIN_IBUTTON, 1);
    furi_delay_us(bit ? 64 : 10);
    portEXIT_CRITICAL(&onewire_lock);
}

static bool onewire_read_bit(void) {
    portENTER_CRITICAL(&onewire_lock);
    gpio_set_level(FOX_PIN_IBUTTON, 0);
    furi_delay_us(6);
    gpio_set_level(FOX_PIN_IBUTTON, 1);
    furi_delay_us(9);
    const bool bit = gpio_get_level(FOX_PIN_IBUTTON) != 0;
    furi_delay_us(55);
    portEXIT_CRITICAL(&onewire_lock);
    return bit;
}

static void onewire_write_byte(uint8_t value) {
    for(int i = 0; i < 8; i++) {
        onewire_write_bit((value >> i) & 1);
    }
}

static uint8_t onewire_read_byte(void) {
    uint8_t value = 0;
    for(int i = 0; i < 8; i++) {
        if(onewire_read_bit()) {
            value |= (uint8_t)(1 << i);
        }
    }
    return value;
}

/* Dallas/Maxim CRC-8 (x^8 + x^5 + x^4 + 1) */
static uint8_t onewire_crc8(const uint8_t* data, size_t length) {
    uint8_t crc = 0;
    for(size_t i = 0; i < length; i++) {
        uint8_t byte = data[i];
        for(int bit = 0; bit < 8; bit++) {
            const uint8_t mix = (crc ^ byte) & 0x01;
            crc >>= 1;
            if(mix) {
                crc ^= 0x8C;
            }
            byte >>= 1;
        }
    }
    return crc;
}

bool furi_hal_ibutton_read_rom(uint8_t rom[8]) {
    furi_check(rom);
    onewire_setup();
    if(!onewire_reset()) {
        return false;
    }
    onewire_write_byte(0x33); /* READ ROM */
    bool all_zero = true;
    for(int i = 0; i < 8; i++) {
        rom[i] = onewire_read_byte();
        if(rom[i] != 0) {
            all_zero = false;
        }
    }
    /* A line stuck low reads as eight zero bytes, whose CRC is also zero. */
    return !all_zero && onewire_crc8(rom, 7) == rom[7];
}
