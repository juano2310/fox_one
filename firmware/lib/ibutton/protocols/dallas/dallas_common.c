#include "dallas_common.h"

#include <one_wire/maxim_crc.h>

#define DALLAS_COMMON_ROM_DATA_KEY_V1 "Data"
#define DALLAS_COMMON_ROM_DATA_KEY_V2 "Rom Data"

bool dallas_common_skip_rom(OneWireHost* host) {
    onewire_host_write(host, DALLAS_COMMON_CMD_SKIP_ROM);
    return true;
}

bool dallas_common_read_rom(OneWireHost* host, DallasCommonRomData* rom_data) {
    onewire_host_write(host, DALLAS_COMMON_CMD_READ_ROM);
    onewire_host_read_bytes(host, rom_data->bytes, sizeof(rom_data->bytes));
    /* A line stuck low reads as zeros, whose CRC is also zero. */
    bool all_zero = true;
    for(size_t i = 0; i < sizeof(rom_data->bytes); i++) {
        all_zero = all_zero && rom_data->bytes[i] == 0;
    }
    return !all_zero && dallas_common_is_valid_crc(rom_data);
}

/* Each ROM bit, least significant first: send it and its complement, then
 * the master says which branch it follows. A master that takes the other
 * branch is talking to someone else: stop. */
bool dallas_common_emulate_search_rom(OneWireSlave* bus, const DallasCommonRomData* rom_data) {
    for(size_t i = 0; i < sizeof(rom_data->bytes); i++) {
        for(int j = 0; j < 8; j++) {
            const bool bit = (rom_data->bytes[i] >> j) & 1;
            if(!onewire_slave_send_bit(bus, bit) || !onewire_slave_send_bit(bus, !bit)) {
                return false;
            }
            if(onewire_slave_receive_bit(bus) != bit) {
                return false;
            }
        }
    }
    return true;
}

bool dallas_common_emulate_read_rom(OneWireSlave* bus, const DallasCommonRomData* rom_data) {
    return onewire_slave_send(bus, rom_data->bytes, sizeof(rom_data->bytes));
}

bool dallas_common_save_rom_data(FlipperFormat* ff, const DallasCommonRomData* rom_data) {
    return flipper_format_write_hex(ff, DALLAS_COMMON_ROM_DATA_KEY_V2, rom_data->bytes, sizeof(rom_data->bytes));
}

bool dallas_common_load_rom_data(FlipperFormat* ff, uint32_t format_version, DallasCommonRomData* rom_data) {
    switch(format_version) {
    case 1:
        return flipper_format_read_hex(ff, DALLAS_COMMON_ROM_DATA_KEY_V1, rom_data->bytes, sizeof(rom_data->bytes));
    case 2:
        return flipper_format_read_hex(ff, DALLAS_COMMON_ROM_DATA_KEY_V2, rom_data->bytes, sizeof(rom_data->bytes));
    default:
        return false;
    }
}

bool dallas_common_is_valid_crc(const DallasCommonRomData* rom_data) {
    return maxim_crc8(rom_data->bytes, sizeof(rom_data->bytes) - 1, MAXIM_CRC8_INIT) == rom_data->fields.checksum;
}
