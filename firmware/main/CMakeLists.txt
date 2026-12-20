# flipper.c belongs to furi (as in flipperzero-firmware) but is compiled here:
# it refers to the application tables, and this is the one component that
# depends on both furi and applications.
idf_component_register(
    SRCS "main.c" "../furi/flipper.c"
    INCLUDE_DIRS "."
    REQUIRES furi furi_hal applications
)
