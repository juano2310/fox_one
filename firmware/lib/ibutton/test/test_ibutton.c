/* Host tests for 1-Wire and iButton: the CRC, the master's byte level and
 * search, the RW1990 (both generations) and TM2004 write procedures against
 * simulated blanks, the slave answering READ ROM and SEARCH ROM to a scripted
 * reader, and the .ibtn file. Built and run by `make -C targets/host unit`. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <flipper_format/flipper_format.h>
#include <ibutton/ibutton_file.h>
#include <ibutton/protocols/blanks/rw1990.h>
#include <ibutton/protocols/blanks/tm2004.h>
#include <ibutton/protocols/dallas/dallas_common.h>
#include <one_wire/maxim_crc.h>
#include <one_wire/one_wire_host.h>
#include <one_wire/one_wire_slave.h>

static int failures = 0;
static int checks = 0;

#define CHECK(condition)                                                \
    do {                                                                \
        checks++;                                                       \
        if(!(condition)) {                                              \
            failures++;                                                 \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #condition); \
        }                                                               \
    } while(0)

static const uint8_t original[8] = {0x01, 0xDE, 0xAD, 0xBE, 0xEF, 0x00, 0x00, 0x29};
static const uint8_t wanted[8] = {0x01, 0x23, 0x45, 0x67, 0x89, 0xAB, 0x00, 0x00}; /* CRC filled in main */

/* ---- a key on the line, bit level (what the master sees) ---- */

typedef enum {
    KeyDS1990, /* read only */
    KeyRW1990v1,
    KeyRW1990v2,
    KeyTM2004,
} KeyKind;

typedef enum {
    StateCommand,
    StateReadRom,
    StateFlag,
    StateWriteRom,
    StateTmAddress,
    StateTmData,
    StateTmEcho,
    StateTmPulse,
    StateTmReadBack,
    StateIgnore,
} KeyState;

typedef struct {
    KeyKind kind;
    uint8_t rom[8];
    bool write_enabled;
    KeyState state;
    uint8_t shift;
    unsigned bits;
    unsigned address;
    uint8_t tm_byte;
    uint64_t delayed_us;
    unsigned resets;
} FakeKey;

static void key_init(FakeKey* key, KeyKind kind) {
    memset(key, 0, sizeof(*key));
    key->kind = kind;
    memcpy(key->rom, original, sizeof(original));
}

static bool key_reset(void* context) {
    FakeKey* key = context;
    key->state = StateCommand;
    key->shift = 0;
    key->bits = 0;
    key->resets++;
    return true;
}

/* Collect a byte, least significant bit first; true when complete. */
static bool collect(FakeKey* key, bool bit) {
    key->shift |= (uint8_t)((bit ? 1u : 0u) << key->bits);
    if(++key->bits < 8) {
        return false;
    }
    key->bits = 0;
    return true;
}

static void key_command(FakeKey* key, uint8_t command) {
    key->state = StateIgnore;
    if(command == 0x33 || command == 0x0F) {
        key->state = StateReadRom;
    } else if(command == 0xD1 && key->kind == KeyRW1990v1) {
        key->state = StateFlag;
    } else if(command == 0x1D && key->kind == KeyRW1990v2) {
        key->state = StateFlag;
    } else if(command == 0xD5 && (key->kind == KeyRW1990v1 || key->kind == KeyRW1990v2)) {
        key->state = StateWriteRom;
    } else if(command == 0x3C && key->kind == KeyTM2004) {
        key->state = StateTmAddress;
        key->address = 0;
    }
}

static void key_write_bit(void* context, bool bit) {
    FakeKey* key = context;
    switch(key->state) {
    case StateCommand:
        if(collect(key, bit)) {
            const uint8_t command = key->shift;
            key->shift = 0;
            key_command(key, command);
        }
        break;
    case StateFlag:
        /* v1: 0 opens, 1 closes. v2: 1 opens, 0 closes. */
        key->write_enabled = key->kind == KeyRW1990v1 ? !bit : bit;
        key->state = StateCommand;
        break;
    case StateWriteRom: {
        const bool stored = key->kind == KeyRW1990v1 ? !bit : bit;
        const unsigned index = key->address * 8 + key->bits;
        if(key->write_enabled) {
            const uint8_t mask = (uint8_t)(1u << (index % 8));
            key->rom[index / 8] = stored ? (key->rom[index / 8] | mask) : (key->rom[index / 8] & (uint8_t)~mask);
        }
        if(++key->bits == 8) {
            key->bits = 0;
            if(++key->address == 8) {
                key->address = 0;
                key->state = StateCommand;
            }
        }
        break;
    }
    case StateTmAddress:
        if(collect(key, bit)) {
            key->shift = 0;
            if(++key->address == 2) {
                key->address = 0;
                key->state = StateTmData;
            }
        }
        break;
    case StateTmData:
        if(collect(key, bit)) {
            key->tm_byte = key->shift;
            key->shift = 0;
            key->state = StateTmEcho;
        }
        break;
    case StateTmPulse:
        if(bit && key->address < 8) {
            key->rom[key->address] = key->tm_byte;
        }
        key->state = StateTmReadBack;
        break;
    default:
        break;
    }
}

static bool key_read_bit(void* context) {
    FakeKey* key = context;
    bool bit = true;
    switch(key->state) {
    case StateReadRom:
        if(key->bits < 64) {
            bit = (key->rom[key->bits / 8] >> (key->bits % 8)) & 1;
            key->bits++;
        }
        break;
    case StateTmEcho:
        bit = (key->tm_byte >> key->bits) & 1;
        if(++key->bits == 8) {
            key->bits = 0;
            key->state = StateTmPulse;
        }
        break;
    case StateTmReadBack:
        bit = key->address < 8 ? (key->rom[key->address] >> key->bits) & 1 : 1;
        if(++key->bits == 8) {
            key->bits = 0;
            key->address++;
            key->state = StateTmData;
        }
        break;
    default:
        break;
    }
    return bit;
}

static void key_delay(void* context, uint32_t us) {
    ((FakeKey*)context)->delayed_us += us;
}

static const OneWireHostBus key_bus = {
    .reset = key_reset,
    .write_bit = key_write_bit,
    .read_bit = key_read_bit,
    .delay_us = key_delay,
};

static void test_crc(void) {
    /* Maxim's application note example ROM */
    const uint8_t rom[7] = {0x02, 0x1C, 0xB8, 0x01, 0x00, 0x00, 0x00};
    CHECK(maxim_crc8(rom, 7, MAXIM_CRC8_INIT) == 0xA2);
    CHECK(maxim_crc8(original, 7, MAXIM_CRC8_INIT) == original[7]);
    DallasCommonRomData data;
    memcpy(data.bytes, original, 8);
    CHECK(dallas_common_is_valid_crc(&data));
    data.bytes[3] ^= 1;
    CHECK(!dallas_common_is_valid_crc(&data));
}

static void test_read_rom(void) {
    FakeKey key;
    key_init(&key, KeyDS1990);
    OneWireHost* host = onewire_host_alloc_bus(&key_bus, &key);
    DallasCommonRomData rom;
    CHECK(onewire_host_reset(host));
    CHECK(dallas_common_read_rom(host, &rom));
    CHECK(memcmp(rom.bytes, original, 8) == 0);
    onewire_host_free(host);
}

static void test_blanks(const uint8_t* target) {
    struct {
        KeyKind kind;
        bool (*write)(OneWireHost*, const uint8_t*, size_t);
        bool expected;
    } cases[] = {
        {KeyRW1990v1, rw1990_write_v1, true},
        {KeyRW1990v2, rw1990_write_v2, true},
        {KeyTM2004, tm2004_write, true},
        {KeyRW1990v2, rw1990_write_v1, false}, /* the other generation's commands */
        {KeyRW1990v1, rw1990_write_v2, false},
        {KeyDS1990, rw1990_write_v1, false}, /* a real DS1990A cannot be written */
        {KeyDS1990, tm2004_write, false},
    };
    for(size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        FakeKey key;
        key_init(&key, cases[i].kind);
        OneWireHost* host = onewire_host_alloc_bus(&key_bus, &key);
        const bool ok = cases[i].write(host, target, 8);
        CHECK(ok == cases[i].expected);
        CHECK((memcmp(key.rom, target, 8) == 0) == cases[i].expected);
        if(!cases[i].expected) {
            CHECK(memcmp(key.rom, original, 8) == 0);
        }
        onewire_host_free(host);
        if(i == 0) {
            /* RW1990: 5 ms after each of 64 bits, 30 ms after each byte, the flag pauses */
            CHECK(key.delayed_us == 10 + 5000 + 64 * 5000 + 8 * 30000 + 10000);
            CHECK(key.resets == 3);
            CHECK(!key.write_enabled); /* closed again */
        }
        if(i == 2) {
            CHECK(key.delayed_us == 8 * (600 + 50000));
        }
    }
}

/* ---- search: several keys on one line, wired-AND ---- */

typedef struct {
    uint8_t roms[3][8];
    size_t count;
    bool active[3];
    bool searching;
    unsigned bit;
    unsigned phase; /* 0: send bit, 1: send complement, 2: take direction */
    uint8_t command;
    unsigned command_bits;
} FakeLine;

static bool line_reset(void* context) {
    FakeLine* line = context;
    for(size_t i = 0; i < line->count; i++) line->active[i] = true;
    line->searching = false;
    line->command = 0;
    line->command_bits = 0;
    line->bit = 0;
    line->phase = 0;
    return line->count > 0;
}

static bool rom_bit(const uint8_t* rom, unsigned bit) {
    return (rom[bit / 8] >> (bit % 8)) & 1;
}

static void line_write_bit(void* context, bool bit) {
    FakeLine* line = context;
    if(!line->searching) {
        line->command |= (uint8_t)((bit ? 1u : 0u) << line->command_bits);
        if(++line->command_bits == 8) {
            line->searching = line->command == 0xF0;
        }
        return;
    }
    if(line->phase == 2) {
        for(size_t i = 0; i < line->count; i++) {
            if(line->active[i] && rom_bit(line->roms[i], line->bit) != bit) line->active[i] = false;
        }
        line->bit++;
        line->phase = 0;
    }
}

static bool line_read_bit(void* context) {
    FakeLine* line = context;
    if(!line->searching || line->phase > 1) return true;
    bool level = true;
    for(size_t i = 0; i < line->count; i++) {
        if(line->active[i]) {
            const bool value = rom_bit(line->roms[i], line->bit);
            level = level && (line->phase == 0 ? value : !value);
        }
    }
    line->phase++;
    return level;
}

static const OneWireHostBus line_bus = {
    .reset = line_reset,
    .write_bit = line_write_bit,
    .read_bit = line_read_bit,
};

static void test_search(void) {
    FakeLine line = {.count = 3};
    memcpy(line.roms[0], original, 8);
    memcpy(line.roms[1], original, 8);
    line.roms[1][1] = 0xDF; /* differs in the second byte */
    memcpy(line.roms[2], original, 8);
    line.roms[2][0] = 0x09;
    OneWireHost* host = onewire_host_alloc_bus(&line_bus, &line);
    uint8_t found[4][8];
    size_t count = 0;
    onewire_host_reset_search(host);
    while(count < 4 && onewire_host_search(host, found[count], OneWireHostSearchModeNormal)) {
        count++;
    }
    CHECK(count == 3);
    bool seen[3] = {false, false, false};
    for(size_t i = 0; i < count; i++) {
        for(size_t j = 0; j < 3; j++) {
            if(memcmp(found[i], line.roms[j], 8) == 0) seen[j] = true;
        }
    }
    CHECK(seen[0] && seen[1] && seen[2]);

    /* Only family 0x09 */
    onewire_host_target_search(host, 0x09);
    uint8_t rom[8];
    CHECK(onewire_host_search(host, rom, OneWireHostSearchModeNormal) && rom[0] == 0x09);

    line.count = 0; /* nobody there */
    onewire_host_reset_search(host);
    CHECK(!onewire_host_search(host, rom, OneWireHostSearchModeNormal));
    onewire_host_free(host);
}

/* ---- the slave, against a scripted reader on a simulated clock ---- */

typedef struct {
    uint32_t t;
    uint32_t lows[400][2]; /* the reader's low intervals [start, end) */
    size_t low_count;
    uint32_t samples[200]; /* when the reader samples its read slots */
    size_t sample_count;
    uint32_t changes[400][2]; /* the slave's line changes: time, level */
    size_t change_count;
    bool slave_low;
    uint32_t script_end;
} ScriptLine;

static bool script_read(void* context) {
    ScriptLine* line = context;
    bool low = line->slave_low;
    for(size_t i = 0; i < line->low_count && !low; i++) {
        low = line->t >= line->lows[i][0] && line->t < line->lows[i][1];
    }
    return !low;
}

static void script_write(void* context, bool level) {
    ScriptLine* line = context;
    line->slave_low = !level;
    if(line->change_count < 400) {
        line->changes[line->change_count][0] = line->t;
        line->changes[line->change_count][1] = level;
        line->change_count++;
    }
}

static uint32_t script_time(void* context) {
    ScriptLine* line = context;
    return line->t++;
}

static const OneWireSlaveBus script_bus = {
    .read = script_read,
    .write = script_write,
    .time_us = script_time,
};

static void script_low(ScriptLine* line, uint32_t length) {
    line->lows[line->low_count][0] = line->script_end;
    line->lows[line->low_count][1] = line->script_end + length;
    line->low_count++;
}

static void script_reset(ScriptLine* line) {
    script_low(line, 480);
    line->script_end += 960;
}

static void script_write_bit(ScriptLine* line, bool bit) {
    script_low(line, bit ? 6 : 60);
    line->script_end += 70;
}

static void script_write_byte(ScriptLine* line, uint8_t value) {
    for(int i = 0; i < 8; i++) script_write_bit(line, (value >> i) & 1);
}

static void script_read_slot(ScriptLine* line) {
    script_low(line, 2);
    line->samples[line->sample_count++] = line->script_end + 13;
    line->script_end += 70;
}

static bool slave_low_at(const ScriptLine* line, uint32_t t) {
    bool low = false;
    for(size_t i = 0; i < line->change_count && line->changes[i][0] <= t; i++) {
        low = !line->changes[i][1];
    }
    return low;
}

typedef struct {
    OneWireSlave* slave;
    DallasCommonRomData rom;
    unsigned results;
    uint8_t last_command;
} EmulatedKey;

static bool emulated_reset(bool is_short, void* context) {
    (void)context;
    return !is_short;
}

static bool emulated_command(uint8_t command, void* context) {
    EmulatedKey* key = context;
    key->last_command = command;
    if(command == DALLAS_COMMON_CMD_READ_ROM || command == DS1990_CMD_READ_ROM) {
        dallas_common_emulate_read_rom(key->slave, &key->rom);
    } else if(command == DALLAS_COMMON_CMD_SEARCH_ROM) {
        dallas_common_emulate_search_rom(key->slave, &key->rom);
    }
    return false;
}

static void emulated_result(void* context) {
    ((EmulatedKey*)context)->results++;
}

static void test_slave(bool search) {
    ScriptLine* line = calloc(1, sizeof(ScriptLine));
    EmulatedKey key = {0};
    memcpy(key.rom.bytes, original, 8);
    key.slave = onewire_slave_alloc_bus(&script_bus, line);
    onewire_slave_set_reset_callback(key.slave, emulated_reset, &key);
    onewire_slave_set_command_callback(key.slave, emulated_command, &key);
    onewire_slave_set_result_callback(key.slave, emulated_result, &key);
    onewire_slave_start(key.slave);
    line->change_count = 0; /* start() releases the line: not part of the exchange */

    script_reset(line);
    if(search) {
        script_write_byte(line, DALLAS_COMMON_CMD_SEARCH_ROM);
        for(unsigned bit = 0; bit < 64; bit++) {
            script_read_slot(line);
            script_read_slot(line);
            script_write_bit(line, rom_bit(original, bit));
        }
    } else {
        script_write_byte(line, DALLAS_COMMON_CMD_READ_ROM);
        for(unsigned bit = 0; bit < 64; bit++) script_read_slot(line);
    }

    line->t = 0; /* the falling edge of the reset */
    onewire_slave_on_edge(key.slave);

    CHECK(key.last_command == (search ? DALLAS_COMMON_CMD_SEARCH_ROM : DALLAS_COMMON_CMD_READ_ROM));
    CHECK(key.results == 1);
    /* Presence: low from about 15 us to at least 60 us after the reset, sampled at 70. */
    CHECK(!slave_low_at(line, 480 + 10));
    CHECK(slave_low_at(line, 480 + 70));
    CHECK(!slave_low_at(line, 480 + 250));
    bool all = true;
    for(unsigned bit = 0; bit < 64; bit++) {
        const bool expected = rom_bit(original, bit);
        if(search) {
            all = all && slave_low_at(line, line->samples[bit * 2]) == !expected;
            all = all && slave_low_at(line, line->samples[bit * 2 + 1]) == expected;
        } else {
            all = all && slave_low_at(line, line->samples[bit]) == !expected;
        }
    }
    CHECK(all);
    CHECK(!line->slave_low); /* released at the end */

    /* A glitch (the line is already high) is ignored. */
    line->low_count = 0;
    onewire_slave_on_edge(key.slave);
    CHECK(key.results == 1);
    /* So is a short low that is not a reset. */
    line->t = 1000000;
    line->script_end = line->t;
    script_low(line, 60);
    onewire_slave_on_edge(key.slave);
    CHECK(key.results == 1);

    onewire_slave_free(key.slave);
    free(line);
}

/* ---- the .ibtn file ---- */

static bool file_has(const char* path, const char* text) {
    FILE* file = fopen(path, "r");
    if(!file) return false;
    char buffer[512];
    const size_t size = fread(buffer, 1, sizeof(buffer) - 1, file);
    fclose(file);
    buffer[size] = 0;
    return strstr(buffer, text) != NULL;
}

static void write_text(const char* path, const char* text) {
    FILE* file = fopen(path, "w");
    if(file) {
        fputs(text, file);
        fclose(file);
    }
}

static uint32_t load(const char* path, char* name, DallasCommonRomData* rom) {
    FlipperFormat* ff = flipper_format_alloc();
    uint32_t version = 0;
    if(flipper_format_load(ff, path)) {
        version = ibutton_file_read_header(ff, name, 24);
        if(version && !dallas_common_load_rom_data(ff, version, rom)) version = 0;
    }
    flipper_format_free(ff);
    return version;
}

static void test_file(void) {
    DallasCommonRomData rom;
    memcpy(rom.bytes, original, 8);
    FlipperFormat* ff = flipper_format_alloc();
    CHECK(ibutton_file_write_header(ff, "DS1990") && dallas_common_save_rom_data(ff, &rom) &&
          flipper_format_save(ff, "test_ibutton.ibtn"));
    flipper_format_free(ff);
    CHECK(file_has(
        "test_ibutton.ibtn",
        "Filetype: Flipper iButton key\nVersion: 2\nProtocol: DS1990\nRom Data: 01 DE AD BE EF 00 00 29\n"));

    char name[24] = "";
    DallasCommonRomData loaded = {0};
    CHECK(load("test_ibutton.ibtn", name, &loaded) == 2);
    CHECK(strcmp(name, "DS1990") == 0 && memcmp(loaded.bytes, original, 8) == 0);

    /* Format 1, as older Flipper firmware wrote it */
    write_text(
        "test_ibutton.ibtn",
        "Filetype: Flipper iButton key\nVersion: 1\n# Key type can be Cyfral, Dallas or Metakom\nKey type: Dallas\n"
        "# Data size for Cyfral is 2, for Metakom is 4, for Dallas is 8\nData: 01 23 45 67 89 AB CD EF\n");
    memset(&loaded, 0, sizeof(loaded));
    CHECK(load("test_ibutton.ibtn", name, &loaded) == 1);
    CHECK(strcmp(name, "Dallas") == 0 && loaded.bytes[0] == 0x01 && loaded.bytes[7] == 0xEF);

    write_text("test_ibutton.ibtn", "Filetype: Flipper RFID key\nVersion: 1\nKey type: EM4100\nData: 01 02 03 04 05\n");
    CHECK(load("test_ibutton.ibtn", name, &loaded) == 0);
    write_text("test_ibutton.ibtn", "Filetype: Flipper iButton key\nVersion: 3\nProtocol: DS1990\nRom Data: 01 02\n");
    CHECK(load("test_ibutton.ibtn", name, &loaded) == 0);
    write_text("test_ibutton.ibtn", "Filetype: Flipper iButton key\nVersion: 2\nProtocol: DS1990\nRom Data: 01 02\n");
    CHECK(load("test_ibutton.ibtn", name, &loaded) == 0); /* short */
    remove("test_ibutton.ibtn");
}

int main(void) {
    uint8_t target[8];
    memcpy(target, wanted, 8);
    target[7] = maxim_crc8(target, 7, MAXIM_CRC8_INIT);

    test_crc();
    test_read_rom();
    test_blanks(target);
    test_search();
    test_slave(false);
    test_slave(true);
    test_file();
    printf("ibutton: %d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
