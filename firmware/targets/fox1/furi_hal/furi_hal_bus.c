#include <furi.h>
#include <furi_hal_bus.h>

#include "driver/i2c_master.h"
#include "driver/spi_master.h"
#include "furi_hal_resources.h"

#define TAG "FuriHalBus"

#define FOX_SPI_HOST SPI2_HOST
#define FOX_RADIO_SPI_HZ (4 * 1000 * 1000)
#define FOX_I2C_HZ 100000

static spi_device_handle_t spi_devices[FuriHalSpiDeviceCount];
static FuriMutex* spi_mutex;

static i2c_master_bus_handle_t i2c_bus;
static i2c_master_dev_handle_t i2c_devices[FuriHalI2cDeviceCount];
static FuriMutex* i2c_mutex;

static void spi_add(FuriHalSpiDevice device, int cs_pin) {
    const spi_device_interface_config_t config = {
        .clock_speed_hz = FOX_RADIO_SPI_HZ,
        .mode = 0,
        .spics_io_num = cs_pin,
        .queue_size = 1,
    };
    ESP_ERROR_CHECK(spi_bus_add_device(FOX_SPI_HOST, &config, &spi_devices[device]));
}

static void i2c_add(FuriHalI2cDevice device, uint16_t address) {
    const i2c_device_config_t config = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address = address,
        .scl_speed_hz = FOX_I2C_HZ,
        .scl_wait_us = 20000, /* the PN532 stretches the clock while it wakes up */
    };
    ESP_ERROR_CHECK(i2c_master_bus_add_device(i2c_bus, &config, &i2c_devices[device]));
}

void furi_hal_bus_init(void) {
    spi_mutex = furi_mutex_alloc(FuriMutexTypeNormal);
    i2c_mutex = furi_mutex_alloc(FuriMutexTypeNormal);

    const spi_bus_config_t spi = {
        .mosi_io_num = FOX_PIN_SPI_MOSI,
        .miso_io_num = FOX_PIN_SPI_MISO,
        .sclk_io_num = FOX_PIN_SPI_SCK,
        .quadwp_io_num = -1,
        .quadhd_io_num = -1,
        .max_transfer_sz = 4096,
    };
    ESP_ERROR_CHECK(spi_bus_initialize(FOX_SPI_HOST, &spi, SPI_DMA_CH_AUTO));
    spi_add(FuriHalSpiDeviceSubGhz433, FOX_PIN_CC1101_433_CS);
    spi_add(FuriHalSpiDeviceSubGhz915, FOX_PIN_CC1101_915_CS);

    const i2c_master_bus_config_t i2c = {
        .i2c_port = I2C_NUM_0,
        .sda_io_num = FOX_PIN_I2C_SDA,
        .scl_io_num = FOX_PIN_I2C_SCL,
        .clk_source = I2C_CLK_SRC_DEFAULT,
        .glitch_ignore_cnt = 7,
        .flags.enable_internal_pullup = true, /* the board also has 4.7k pull-ups */
    };
    ESP_ERROR_CHECK(i2c_new_master_bus(&i2c, &i2c_bus));
    i2c_add(FuriHalI2cDeviceNfc, FOX_I2C_ADDR_PN532);
    i2c_add(FuriHalI2cDeviceFuelGauge, FOX_I2C_ADDR_MAX17048);
    FURI_LOG_I(TAG, "SPI and I2C ready");
}

bool furi_hal_spi_trx(FuriHalSpiDevice device, const uint8_t* tx, uint8_t* rx, size_t length) {
    furi_check(device < FuriHalSpiDeviceCount && length > 0);
    spi_transaction_t transaction = {
        .length = length * 8,
        .tx_buffer = tx,
        .rx_buffer = rx,
    };
    furi_mutex_acquire(spi_mutex, FuriWaitForever);
    const esp_err_t err = spi_device_polling_transmit(spi_devices[device], &transaction);
    furi_mutex_release(spi_mutex);
    return err == ESP_OK;
}

bool furi_hal_i2c_tx(FuriHalI2cDevice device, const uint8_t* data, size_t length, uint32_t timeout_ms) {
    furi_check(device < FuriHalI2cDeviceCount);
    furi_mutex_acquire(i2c_mutex, FuriWaitForever);
    const esp_err_t err = i2c_master_transmit(i2c_devices[device], data, length, (int)timeout_ms);
    furi_mutex_release(i2c_mutex);
    return err == ESP_OK;
}

bool furi_hal_i2c_rx(FuriHalI2cDevice device, uint8_t* data, size_t length, uint32_t timeout_ms) {
    furi_check(device < FuriHalI2cDeviceCount);
    furi_mutex_acquire(i2c_mutex, FuriWaitForever);
    const esp_err_t err = i2c_master_receive(i2c_devices[device], data, length, (int)timeout_ms);
    furi_mutex_release(i2c_mutex);
    return err == ESP_OK;
}

bool furi_hal_i2c_trx(
    FuriHalI2cDevice device,
    const uint8_t* tx,
    size_t tx_length,
    uint8_t* rx,
    size_t rx_length,
    uint32_t timeout_ms) {
    furi_check(device < FuriHalI2cDeviceCount);
    furi_mutex_acquire(i2c_mutex, FuriWaitForever);
    const esp_err_t err =
        i2c_master_transmit_receive(i2c_devices[device], tx, tx_length, rx, rx_length, (int)timeout_ms);
    furi_mutex_release(i2c_mutex);
    return err == ESP_OK;
}
