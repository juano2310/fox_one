# Portable libraries: no ESP-IDF or RTOS driver calls in here, so the same
# sources also build on a PC for tests (toolbox/test). lib/nfc uses FuriString
# and FlipperFormat and the small nfc_platform interface (the HAL registers an
# implementation), so it needs furi for the string and check helpers but still
# no hardware. drivers/pn532_sim.c is host/test only and is not built here.
idf_component_register(
    SRCS
        "toolbox/json_writer.c"
        "toolbox/json_reader.c"
        "toolbox/frame_codec.c"
        "toolbox/bit_buffer.c"
        "toolbox/simple_array.c"
        "drivers/cc1101.c"
        "drivers/pn532.c"
        "flipper_format/flipper_format.c"
        "subghz/subghz_key.c"
        "infrared/infrared_signal.c"
        "lfrfid/em4100.c"
        "hid/hid_report.c"
        "nfc/nfc.c"
        "nfc/nfc_platform.c"
        "nfc/nfc_poller.c"
        "nfc/nfc_scanner.c"
        "nfc/nfc_listener.c"
        "nfc/nfc_device.c"
        "nfc/helpers/iso14443_crc.c"
        "nfc/helpers/nfc_util.c"
        "nfc/helpers/nfc_data_generator.c"
        "nfc/protocols/nfc_protocol.c"
        "nfc/protocols/iso14443_3a/iso14443_3a.c"
        "nfc/protocols/iso14443_3a/iso14443_3a_poller.c"
        "nfc/protocols/iso14443_3a/iso14443_3a_poller_sync.c"
        "nfc/protocols/iso14443_4a/iso14443_4a.c"
        "nfc/protocols/iso14443_4a/iso14443_4a_poller.c"
        "nfc/protocols/iso14443_3b/iso14443_3b.c"
        "nfc/protocols/iso14443_4b/iso14443_4b.c"
        "nfc/protocols/iso14443_4b/iso14443_4b_poller.c"
        "nfc/protocols/felica/felica.c"
        "nfc/protocols/felica/felica_poller.c"
        "nfc/protocols/mf_ultralight/mf_ultralight.c"
        "nfc/protocols/mf_ultralight/mf_ultralight_poller.c"
        "nfc/protocols/mf_ultralight/mf_ultralight_poller_sync.c"
        "nfc/protocols/mf_classic/mf_classic.c"
        "nfc/protocols/mf_classic/mf_classic_poller.c"
        "nfc/protocols/mf_classic/mf_classic_poller_sync.c"
    INCLUDE_DIRS "."
    REQUIRES furi
)
