idf_component_register(
    SRCS "h2_main.c"
    PRIV_REQUIRES ieee802154 esp_driver_uart esp_phy nvs_flash
)
