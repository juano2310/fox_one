#pragma once

#include <stdbool.h>
#include <stdint.h>

#include <flipper_format/flipper_format.h>
#include <one_wire/one_wire_host.h>
#include <one_wire/one_wire_slave.h>

#ifdef __cplusplus
extern "C" {
#endif

/* What every Dallas 1-Wire key shares (Flipper's
 * lib/ibutton/protocols/dallas/dallas_common.h, the ROM part): the 8-byte
 * ROM, its CRC, reading it, answering READ ROM and SEARCH ROM as a slave,
 * and its line in a .ibtn file. Memory commands (DS1992/1996/1971) are not
 * implemented on Fox One. */

#define DALLAS_COMMON_MANUFACTURER_NAME "Dallas"

#define DALLAS_COMMON_CMD_READ_ROM 0x33U
#define DALLAS_COMMON_CMD_MATCH_ROM 0x55U
#define DALLAS_COMMON_CMD_SKIP_ROM 0xCCU
#define DALLAS_COMMON_CMD_COND_SEARCH 0xECU
#define DALLAS_COMMON_CMD_SEARCH_ROM 0xF0U

#define DALLAS_COMMON_CMD_OVERDRIVE_SKIP_ROM 0x3CU
#define DALLAS_COMMON_CMD_OVERDRIVE_MATCH_ROM 0x69U

/** DS1990A's other READ ROM command. */
#define DS1990_CMD_READ_ROM 0x0FU

typedef union {
    struct {
        uint8_t family_code;
        uint8_t serial_number[6];
        uint8_t checksum;
    } fields;
    uint8_t bytes[8];
} DallasCommonRomData;

bool dallas_common_skip_rom(OneWireHost* host);
/** READ ROM (after a reset); true if the CRC matches. */
bool dallas_common_read_rom(OneWireHost* host, DallasCommonRomData* rom_data);

bool dallas_common_emulate_search_rom(OneWireSlave* bus, const DallasCommonRomData* rom_data);
bool dallas_common_emulate_read_rom(OneWireSlave* bus, const DallasCommonRomData* rom_data);

/** "Rom Data" (format 2) or "Data" (format 1). */
bool dallas_common_save_rom_data(FlipperFormat* ff, const DallasCommonRomData* rom_data);
bool dallas_common_load_rom_data(FlipperFormat* ff, uint32_t format_version, DallasCommonRomData* rom_data);

bool dallas_common_is_valid_crc(const DallasCommonRomData* rom_data);

#ifdef __cplusplus
}
#endif
