#include <furi.h>

#include <stdlib.h>
#include <string.h>

#include <flipper_format/flipper_format.h>
#include <ibutton/ibutton_file.h>
#include <ibutton/protocols/blanks/rw1990.h>
#include <ibutton/protocols/blanks/tm2004.h>
#include <ibutton/protocols/dallas/dallas_common.h>
#include <one_wire/maxim_crc.h>

#include "ibutton_protocols_i.h"

/* Flipper's protocol list, with Flipper's ids. See ibutton_protocols.h for
 * what each does on Fox One. */

typedef enum {
    iButtonProtocolDS1990,
    iButtonProtocolDS1992,
    iButtonProtocolDS1996,
    iButtonProtocolDS1971,
    iButtonProtocolDSGeneric,
    iButtonProtocolCyfral,
    iButtonProtocolMetakom,
    iButtonProtocolCount,
} iButtonProtocol;

#define DS1990_FAMILY_CODE 0x01U

typedef struct {
    const char* name;
    const char* manufacturer;
    uint32_t features; /* what Fox One does with it */
    bool has_rom; /* a Dallas ROM Fox One reads, saves and emulates */
} iButtonProtocolInfo;

static const iButtonProtocolInfo protocol_info[iButtonProtocolCount] = {
    [iButtonProtocolDS1990] = {"DS1990", DALLAS_COMMON_MANUFACTURER_NAME, iButtonProtocolFeatureWriteId, true},
    [iButtonProtocolDS1992] = {"DS1992", DALLAS_COMMON_MANUFACTURER_NAME, 0, false},
    [iButtonProtocolDS1996] = {"DS1996", DALLAS_COMMON_MANUFACTURER_NAME, 0, false},
    [iButtonProtocolDS1971] = {"DS1971", DALLAS_COMMON_MANUFACTURER_NAME, 0, false},
    [iButtonProtocolDSGeneric] = {"DSGeneric", DALLAS_COMMON_MANUFACTURER_NAME, 0, true},
    [iButtonProtocolCyfral] = {"Cyfral", "Cyfral", 0, false},
    [iButtonProtocolMetakom] = {"Metakom", "Metakom", 0, false},
};

typedef struct {
    DallasCommonRomData rom_data;
} iButtonRomKeyData;

struct iButtonProtocols {
    OneWireHost* host;
    OneWireSlave* slave;
    iButtonRomKeyData emulated_key; /* a copy: the interrupt reads it */
    volatile uint32_t emulated_count;
};

static bool protocol_is_valid_id(iButtonProtocolId id) {
    return id >= 0 && id < iButtonProtocolCount;
}

static iButtonRomKeyData* key_data(const iButtonKey* key) {
    return ibutton_key_get_protocol_data(key);
}

iButtonProtocols* ibutton_protocols_alloc(void) {
    iButtonProtocols* protocols = calloc(1, sizeof(iButtonProtocols));
    furi_check(protocols);
    protocols->host = onewire_host_alloc(NULL);
    protocols->slave = onewire_slave_alloc(NULL);
    return protocols;
}

void ibutton_protocols_free(iButtonProtocols* protocols) {
    furi_check(protocols);
    onewire_slave_free(protocols->slave);
    onewire_host_free(protocols->host);
    free(protocols);
}

uint32_t ibutton_protocols_get_protocol_count(void) {
    return iButtonProtocolCount;
}

size_t ibutton_protocols_get_max_data_size(iButtonProtocols* protocols) {
    UNUSED(protocols);
    return sizeof(iButtonRomKeyData);
}

iButtonProtocolId ibutton_protocols_get_id_by_name(iButtonProtocols* protocols, const char* name) {
    UNUSED(protocols);
    furi_check(name);
    if(strcmp(name, "Dallas") == 0) {
        return iButtonProtocolDS1990; /* format 1 files */
    }
    for(iButtonProtocolId id = 0; id < iButtonProtocolCount; id++) {
        if(strcmp(protocol_info[id].name, name) == 0) {
            return id;
        }
    }
    return iButtonProtocolIdInvalid;
}

const char* ibutton_protocols_get_manufacturer(iButtonProtocols* protocols, iButtonProtocolId id) {
    UNUSED(protocols);
    furi_check(protocol_is_valid_id(id));
    return protocol_info[id].manufacturer;
}

const char* ibutton_protocols_get_name(iButtonProtocols* protocols, iButtonProtocolId id) {
    UNUSED(protocols);
    furi_check(protocol_is_valid_id(id));
    return protocol_info[id].name;
}

uint32_t ibutton_protocols_get_features(iButtonProtocols* protocols, iButtonProtocolId id) {
    UNUSED(protocols);
    furi_check(protocol_is_valid_id(id));
    return protocol_info[id].features;
}

bool ibutton_protocols_read(iButtonProtocols* protocols, iButtonKey* key) {
    furi_check(protocols && key);
    DallasCommonRomData rom;
    onewire_host_start(protocols->host);
    const bool ok = onewire_host_reset(protocols->host) && dallas_common_read_rom(protocols->host, &rom);
    onewire_host_stop(protocols->host);
    if(ok) {
        ibutton_key_reset(key);
        ibutton_key_set_protocol_id(
            key, rom.fields.family_code == DS1990_FAMILY_CODE ? iButtonProtocolDS1990 : iButtonProtocolDSGeneric);
        key_data(key)->rom_data = rom;
    }
    return ok;
}

bool ibutton_protocols_write_id(iButtonProtocols* protocols, iButtonKey* key) {
    furi_check(protocols && key);
    if(!(ibutton_protocols_get_features(protocols, ibutton_key_get_protocol_id(key)) & iButtonProtocolFeatureWriteId)) {
        return false;
    }
    const uint8_t* rom = key_data(key)->rom_data.bytes;
    OneWireHost* host = protocols->host;
    onewire_host_start(host);
    /* Flipper's order; TM01x blanks are not tried (they need other timings). */
    const bool ok = rw1990_write_v1(host, rom, 8) || rw1990_write_v2(host, rom, 8) || tm2004_write(host, rom, 8);
    onewire_host_stop(host);
    return ok;
}

bool ibutton_protocols_write_copy(iButtonProtocols* protocols, iButtonKey* key) {
    UNUSED(protocols);
    UNUSED(key);
    return false;
}

static bool emulate_reset_callback(bool is_short, void* context) {
    UNUSED(context);
    return !is_short; /* normal speed only */
}

static bool emulate_command_callback(uint8_t command, void* context) {
    iButtonProtocols* protocols = context;
    switch(command) {
    case DALLAS_COMMON_CMD_SEARCH_ROM:
        dallas_common_emulate_search_rom(protocols->slave, &protocols->emulated_key.rom_data);
        break;
    case DALLAS_COMMON_CMD_READ_ROM:
    case DS1990_CMD_READ_ROM:
        dallas_common_emulate_read_rom(protocols->slave, &protocols->emulated_key.rom_data);
        break;
    default:
        break;
    }
    return false; /* one command per reset, as a DS1990A */
}

static void emulate_result_callback(void* context) {
    iButtonProtocols* protocols = context;
    protocols->emulated_count++;
}

void ibutton_protocols_emulate_start(iButtonProtocols* protocols, iButtonKey* key) {
    furi_check(protocols && key);
    const iButtonProtocolId id = ibutton_key_get_protocol_id(key);
    furi_check(protocol_is_valid_id(id));
    if(!protocol_info[id].has_rom) {
        FURI_LOG_W("iButtonProtocols", "%s keys cannot be emulated", protocol_info[id].name);
        return;
    }
    protocols->emulated_key = *key_data(key);
    onewire_slave_set_reset_callback(protocols->slave, emulate_reset_callback, protocols);
    onewire_slave_set_command_callback(protocols->slave, emulate_command_callback, protocols);
    onewire_slave_set_result_callback(protocols->slave, emulate_result_callback, protocols);
    onewire_slave_start(protocols->slave);
}

void ibutton_protocols_emulate_stop(iButtonProtocols* protocols, iButtonKey* key) {
    furi_check(protocols);
    UNUSED(key);
    onewire_slave_stop(protocols->slave);
}

uint32_t ibutton_protocols_get_emulated_count(iButtonProtocols* protocols) {
    return protocols->emulated_count;
}

bool ibutton_protocols_save(iButtonProtocols* protocols, const iButtonKey* key, const char* file_name) {
    furi_check(protocols && key && file_name);
    const iButtonProtocolId id = ibutton_key_get_protocol_id(key);
    if(!protocol_is_valid_id(id) || !protocol_info[id].has_rom) {
        return false;
    }
    FlipperFormat* ff = flipper_format_alloc();
    furi_check(ff);
    const bool ok = ibutton_file_write_header(ff, protocol_info[id].name) &&
                    dallas_common_save_rom_data(ff, &key_data(key)->rom_data) && flipper_format_save(ff, file_name);
    flipper_format_free(ff);
    return ok;
}

bool ibutton_protocols_load(iButtonProtocols* protocols, iButtonKey* key, const char* file_name) {
    furi_check(protocols && key && file_name);
    FlipperFormat* ff = flipper_format_alloc();
    furi_check(ff);
    bool ok = false;
    char name[24];
    if(flipper_format_load(ff, file_name)) {
        const uint32_t version = ibutton_file_read_header(ff, name, sizeof(name));
        const iButtonProtocolId id = version ? ibutton_protocols_get_id_by_name(protocols, name) : iButtonProtocolIdInvalid;
        DallasCommonRomData rom;
        if(protocol_is_valid_id(id) && protocol_info[id].has_rom && dallas_common_load_rom_data(ff, version, &rom)) {
            ibutton_key_reset(key);
            ibutton_key_set_protocol_id(key, id);
            key_data(key)->rom_data = rom;
            ok = true;
        }
    }
    flipper_format_free(ff);
    return ok;
}

static void render_rom(const iButtonKey* key, FuriString* result) {
    const uint8_t* rom = key_data(key)->rom_data.bytes;
    furi_string_cat_printf(result, "ID: ");
    for(size_t i = 0; i < 8; i++) {
        furi_string_cat_printf(result, "%02X ", rom[i]);
    }
}

void ibutton_protocols_render_uid(iButtonProtocols* protocols, const iButtonKey* key, FuriString* result) {
    UNUSED(protocols);
    furi_check(key && result);
    if(protocol_is_valid_id(ibutton_key_get_protocol_id(key)) && protocol_info[ibutton_key_get_protocol_id(key)].has_rom) {
        render_rom(key, result);
    }
}

void ibutton_protocols_render_data(iButtonProtocols* protocols, const iButtonKey* key, FuriString* result) {
    /* Memory contents: none of the keys Fox One reads has any. */
    UNUSED(protocols);
    UNUSED(key);
    UNUSED(result);
}

void ibutton_protocols_render_brief_data(iButtonProtocols* protocols, const iButtonKey* key, FuriString* result) {
    UNUSED(protocols);
    furi_check(key && result);
    const iButtonProtocolId id = ibutton_key_get_protocol_id(key);
    if(protocol_is_valid_id(id) && protocol_info[id].has_rom) {
        render_rom(key, result);
        furi_string_cat_printf(result, "\nFamily Code: %02X\n", key_data(key)->rom_data.fields.family_code);
    }
}

void ibutton_protocols_render_error(iButtonProtocols* protocols, const iButtonKey* key, FuriString* result) {
    furi_check(key && result);
    if(!ibutton_protocols_is_valid(protocols, key)) {
        const DallasCommonRomData* rom = &key_data(key)->rom_data;
        furi_string_printf(
            result,
            "CRC Error\nExpected %02X, got %02X",
            maxim_crc8(rom->bytes, sizeof(rom->bytes) - 1, MAXIM_CRC8_INIT),
            rom->fields.checksum);
    }
}

bool ibutton_protocols_is_valid(iButtonProtocols* protocols, const iButtonKey* key) {
    UNUSED(protocols);
    furi_check(key);
    const iButtonProtocolId id = ibutton_key_get_protocol_id(key);
    return protocol_is_valid_id(id) && protocol_info[id].has_rom && dallas_common_is_valid_crc(&key_data(key)->rom_data);
}

bool ibutton_protocols_is_writable(iButtonProtocols* protocols, const iButtonKey* key) {
    const iButtonProtocolId id = ibutton_key_get_protocol_id(key);
    return protocol_is_valid_id(id) && (ibutton_protocols_get_features(protocols, id) & iButtonProtocolFeatureWriteId);
}

void ibutton_protocols_get_editable_data(iButtonProtocols* protocols, const iButtonKey* key, iButtonEditableData* editable) {
    UNUSED(protocols);
    furi_check(key && editable);
    editable->ptr = key_data(key)->rom_data.bytes;
    editable->size = sizeof(DallasCommonRomData);
}

void ibutton_protocols_apply_edits(iButtonProtocols* protocols, const iButtonKey* key) {
    UNUSED(protocols);
    UNUSED(key);
}
