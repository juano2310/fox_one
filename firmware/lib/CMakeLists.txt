# Portable libraries: no ESP-IDF or RTOS calls in here, so the same sources
# also build on a PC for tests (toolbox/test).
idf_component_register(
    SRCS
        "toolbox/json_writer.c"
        "toolbox/json_reader.c"
        "toolbox/frame_codec.c"
        "drivers/cc1101.c"
        "drivers/pn532.c"
        "flipper_format/flipper_format.c"
        "subghz/subghz_key.c"
        "subghz/subghz_tx_shaper.c"
        "subghz/devices/cc1101_configs.c"
        "infrared/infrared_signal.c"
        "lfrfid/em4100.c"
        "lfrfid/lfrfid_dict_file.c"
        "lfrfid/tools/t5577.c"
        "toolbox/protocols/protocol_dict.c"
        "hid/hid_report.c"
    INCLUDE_DIRS "."
)
