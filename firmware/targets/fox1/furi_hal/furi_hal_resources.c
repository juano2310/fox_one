#include "furi_hal_resources.h"

#include "driver/gpio.h"

static void output(int pin, int level) {
    gpio_set_level(pin, level);
    gpio_config_t config = {
        .pin_bit_mask = 1ULL << pin,
        .mode = GPIO_MODE_OUTPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    gpio_config(&config);
    gpio_set_level(pin, level);
}

static void input(int pin, bool pull_up) {
    gpio_config_t config = {
        .pin_bit_mask = 1ULL << pin,
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = pull_up ? GPIO_PULLUP_ENABLE : GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    gpio_config(&config);
}

void furi_hal_resources_init(void) {
    /* Every chip select high before the SPI bus is touched: the SD card is
     * initialised on a bus it shares with both radios. */
    output(FOX_PIN_CC1101_433_CS, 1);
    output(FOX_PIN_CC1101_915_CS, 1);
    output(FOX_PIN_SD_CS, 1);

    input(FOX_PIN_CC1101_433_GDO0, false);
    input(FOX_PIN_CC1101_433_GDO2, false);
    input(FOX_PIN_CC1101_915_GDO0, false);
    input(FOX_PIN_CC1101_915_GDO2, false);

    /* NFC controller powered down until the NFC app needs it. */
    output(FOX_PIN_NFC_RST, 0);
    input(FOX_PIN_NFC_IRQ, true);

    output(FOX_PIN_IR_TX, 0);
    input(FOX_PIN_IR_RX, true);

    /* 125 kHz reader: supply off. With the supply off the level shifters are
     * unpowered, so MOD and SHD are simply parked low. */
    output(FOX_PIN_LF_BOOST_EN, 0);
    output(FOX_PIN_RFID_MOD, 0);
    output(FOX_PIN_RFID_SHD, 0);
    input(FOX_PIN_RFID_DEMOD, false);
    input(FOX_PIN_RFID_RDY_CLK, false);

    /* The 802.15.4 co-processor stays in reset until an application starts it (furi_hal_h2). */
    output(FOX_PIN_H2_EN, 0);
    input(FOX_PIN_H2_BOOT, true);

    output(FOX_PIN_LED_STATUS, 0);
}
