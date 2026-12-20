file(GLOB furi_sources "core/*.c")

# flipper.c is compiled by the main component: it refers to the application
# tables, which live in the applications component.
idf_component_register(
    SRCS ${furi_sources} "furi.c"
    INCLUDE_DIRS "."
    REQUIRES freertos log esp_timer esp_rom
)
