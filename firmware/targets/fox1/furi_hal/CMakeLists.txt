# Hardware abstraction for the Fox One board (ESP32-S3-MINI-1).
# A second board would be targets/<name>/furi_hal with the same headers.
# idf_component.yml adds espressif/esp_tinyusb (the USB device).
file(GLOB hal_sources "*.c")

idf_component_register(
    SRCS ${hal_sources}
    INCLUDE_DIRS "." "../../furi_hal_include"
    REQUIRES furi lib
    PRIV_REQUIRES
        bt
        nvs_flash
        fatfs
        sdmmc
        esp_driver_gpio
        esp_driver_rmt
        esp_driver_uart
        esp_driver_spi
        esp_driver_i2c
        esp_driver_sdspi
)
