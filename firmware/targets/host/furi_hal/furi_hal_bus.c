#include <furi.h>
#include <furi_hal_bus.h>

/* No buses on a PC. The simulated radio and NFC HALs do not go through them. */

void furi_hal_bus_init(void) {
}

bool furi_hal_spi_trx(FuriHalSpiDevice device, const uint8_t* tx, uint8_t* rx, size_t length) {
    UNUSED(device);
    UNUSED(tx);
    UNUSED(rx);
    UNUSED(length);
    return false;
}

bool furi_hal_i2c_tx(FuriHalI2cDevice device, const uint8_t* data, size_t length, uint32_t timeout_ms) {
    UNUSED(device);
    UNUSED(data);
    UNUSED(length);
    UNUSED(timeout_ms);
    return false;
}

bool furi_hal_i2c_rx(FuriHalI2cDevice device, uint8_t* data, size_t length, uint32_t timeout_ms) {
    UNUSED(device);
    UNUSED(data);
    UNUSED(length);
    UNUSED(timeout_ms);
    return false;
}

bool furi_hal_i2c_trx(
    FuriHalI2cDevice device,
    const uint8_t* tx,
    size_t tx_length,
    uint8_t* rx,
    size_t rx_length,
    uint32_t timeout_ms) {
    UNUSED(device);
    UNUSED(tx);
    UNUSED(tx_length);
    UNUSED(rx);
    UNUSED(rx_length);
    UNUSED(timeout_ms);
    return false;
}
