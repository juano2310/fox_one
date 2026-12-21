#include <furi.h>
#include <furi_hal_ibutton.h>
#include <one_wire/maxim_crc.h>

#include "driver/gpio.h"
#include "esp_timer.h"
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
bool furi_hal_ibutton_onewire_reset(void) {
    onewire_setup();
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

void furi_hal_ibutton_onewire_write_bit(bool bit) {
    onewire_setup();
    portENTER_CRITICAL(&onewire_lock);
    gpio_set_level(FOX_PIN_IBUTTON, 0);
    furi_delay_us(bit ? 6 : 60);
    gpio_set_level(FOX_PIN_IBUTTON, 1);
    furi_delay_us(bit ? 64 : 10);
    portEXIT_CRITICAL(&onewire_lock);
}

bool furi_hal_ibutton_onewire_read_bit(void) {
    onewire_setup();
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
        furi_hal_ibutton_onewire_write_bit((value >> i) & 1);
    }
}

static uint8_t onewire_read_byte(void) {
    uint8_t value = 0;
    for(int i = 0; i < 8; i++) {
        if(furi_hal_ibutton_onewire_read_bit()) {
            value |= (uint8_t)(1 << i);
        }
    }
    return value;
}

bool furi_hal_ibutton_read_rom(uint8_t rom[8]) {
    furi_check(rom);
    onewire_setup();
    if(!furi_hal_ibutton_onewire_reset()) {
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
    return !all_zero && maxim_crc8(rom, 7, MAXIM_CRC8_INIT) == rom[7];
}

/* ---- Flipper's pin functions ---- */

void furi_hal_ibutton_init(void) {
    furi_hal_ibutton_pin_reset();
}

void furi_hal_ibutton_pin_configure(void) {
    onewire_setup();
    gpio_set_level(FOX_PIN_IBUTTON, 1);
}

void furi_hal_ibutton_pin_reset(void) {
    furi_hal_ibutton_slave_stop();
    gpio_set_level(FOX_PIN_IBUTTON, 1);
    gpio_set_direction(FOX_PIN_IBUTTON, GPIO_MODE_INPUT);
    onewire_ready = false;
}

void furi_hal_ibutton_pin_write(const bool state) {
    gpio_set_level(FOX_PIN_IBUTTON, state ? 1 : 0);
}

bool furi_hal_ibutton_pin_read(void) {
    return gpio_get_level(FOX_PIN_IBUTTON) != 0;
}

/* ---- slave: a falling-edge interrupt; the protocol runs in the callback ---- */

static FuriHalIbuttonEdgeCallback slave_callback;
static void* slave_context;
static bool slave_running;

static void slave_isr(void* arg) {
    UNUSED(arg);
    if(slave_callback) {
        slave_callback(slave_context);
    }
}

void furi_hal_ibutton_slave_start(FuriHalIbuttonEdgeCallback callback, void* context) {
    furi_check(callback);
    furi_hal_ibutton_slave_stop();
    onewire_setup();
    gpio_set_level(FOX_PIN_IBUTTON, 1);
    slave_callback = callback;
    slave_context = context;
    /* Already installed by another driver is fine. */
    const esp_err_t installed = gpio_install_isr_service(0);
    furi_check(installed == ESP_OK || installed == ESP_ERR_INVALID_STATE);
    gpio_set_intr_type(FOX_PIN_IBUTTON, GPIO_INTR_NEGEDGE);
    furi_check(gpio_isr_handler_add(FOX_PIN_IBUTTON, slave_isr, NULL) == ESP_OK);
    gpio_intr_enable(FOX_PIN_IBUTTON);
    slave_running = true;
}

void furi_hal_ibutton_slave_stop(void) {
    if(!slave_running) {
        return;
    }
    gpio_intr_disable(FOX_PIN_IBUTTON);
    gpio_isr_handler_remove(FOX_PIN_IBUTTON);
    gpio_set_intr_type(FOX_PIN_IBUTTON, GPIO_INTR_DISABLE);
    gpio_set_level(FOX_PIN_IBUTTON, 1);
    slave_callback = NULL;
    slave_context = NULL;
    slave_running = false;
}

uint32_t furi_hal_ibutton_time_us(void) {
    return (uint32_t)esp_timer_get_time();
}
