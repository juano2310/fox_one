#pragma once

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Pin map of the Fox One board (ESP32-S3-MINI-1). Keep in step with the
 * schematic: this file is the only place GPIO numbers appear. */

#define FOX_PIN_I2C_SDA 1
#define FOX_PIN_I2C_SCL 2

#define FOX_PIN_CC1101_433_GDO0 4
#define FOX_PIN_CC1101_433_GDO2 5
#define FOX_PIN_CC1101_915_GDO0 6
#define FOX_PIN_CC1101_915_GDO2 7
#define FOX_PIN_CC1101_915_CS 9
#define FOX_PIN_CC1101_433_CS 10

#define FOX_PIN_NFC_IRQ 8
#define FOX_PIN_NFC_RST 15 /* PN532 RSTPD_N: low = power-down */

#define FOX_PIN_SPI_MOSI 11
#define FOX_PIN_SPI_SCK 12
#define FOX_PIN_SPI_MISO 13
#define FOX_PIN_SD_CS 14

#define FOX_PIN_IR_RX 16
#define FOX_PIN_IR_TX 38 /* high = IR LED on */

#define FOX_PIN_H2_UART_TX 17
#define FOX_PIN_H2_UART_RX 18
#define FOX_PIN_H2_EN 21 /* low = ESP32-H2 held in reset */
#define FOX_PIN_H2_BOOT 43

/* EM4095 125 kHz front end. MOD and SHD reach the chip through inverting
 * level shifters: a low GPIO puts a HIGH on the chip pin. */
#define FOX_PIN_RFID_DEMOD 39
#define FOX_PIN_RFID_MOD 40
#define FOX_PIN_RFID_SHD 41
#define FOX_PIN_RFID_RDY_CLK 42
#define FOX_PIN_LF_BOOST_EN 48 /* high = 5 V supply for the EM4095 on */

#define FOX_PIN_IBUTTON 44
#define FOX_PIN_LED_STATUS 47 /* high = on */

/** I2C addresses */
#define FOX_I2C_ADDR_PN532 0x24
#define FOX_I2C_ADDR_MAX17048 0x36

/** Put every pin in a safe state: radios deselected, IR LED off, 125 kHz supply off. */
void furi_hal_resources_init(void);

#ifdef __cplusplus
}
#endif
