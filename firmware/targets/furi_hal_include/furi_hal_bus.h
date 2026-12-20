#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* The shared SPI bus (two CC1101 radios and the SD card) and the I2C bus
 * (NFC controller and fuel gauge). */

typedef enum {
    FuriHalSpiDeviceSubGhz433,
    FuriHalSpiDeviceSubGhz915,
    FuriHalSpiDeviceCount,
} FuriHalSpiDevice;

typedef enum {
    FuriHalI2cDeviceNfc,
    FuriHalI2cDeviceFuelGauge,
    FuriHalI2cDeviceCount,
} FuriHalI2cDevice;

void furi_hal_bus_init(void);

/** One full-duplex transfer with chip select held for its whole length. */
bool furi_hal_spi_trx(FuriHalSpiDevice device, const uint8_t* tx, uint8_t* rx, size_t length);

bool furi_hal_i2c_tx(FuriHalI2cDevice device, const uint8_t* data, size_t length, uint32_t timeout_ms);
bool furi_hal_i2c_rx(FuriHalI2cDevice device, uint8_t* data, size_t length, uint32_t timeout_ms);

/** Write then read with a repeated start (register read). */
bool furi_hal_i2c_trx(
    FuriHalI2cDevice device,
    const uint8_t* tx,
    size_t tx_length,
    uint8_t* rx,
    size_t rx_length,
    uint32_t timeout_ms);

#ifdef __cplusplus
}
#endif
