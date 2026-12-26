#include <string.h>
#include <time.h>

#include <furi.h>
#include <furi_hal_ibutton.h>

/* A pretend key on the contacts: an RW1990 (first generation) blank that
 * answers as the DS1990A 01 DE AD BE EF 00 00 29. It is modelled at the bit
 * level, so writing it with Flipper's procedure changes what it answers.
 * furi_hal_ibutton_read_rom sees it "touched" on every fifth poll, the
 * 1-Wire primitives always. Emulation only logs: no reader touches Fox One
 * here. */

#define TAG "FuriHalIbutton"

typedef enum {
    KeyIdle, /* after a reset, waiting for a command byte */
    KeyCommand,
    KeyReadRom, /* sending the ROM */
    KeyWriteFlag, /* 0xD1: the next bit is the record flag */
    KeyWriteRom, /* 0xD5: taking ROM bits */
    KeyIgnore, /* a command this key does not know */
} KeyState;

static struct {
    uint8_t rom[8];
    bool initialised;
    bool write_enabled;
    KeyState state;
    uint8_t command;
    unsigned bits;
} key;

static void key_init(void) {
    if(!key.initialised) {
        static const uint8_t rom[8] = {0x01, 0xDE, 0xAD, 0xBE, 0xEF, 0x00, 0x00, 0x29};
        memcpy(key.rom, rom, sizeof(rom));
        key.initialised = true;
    }
}

bool furi_hal_ibutton_onewire_reset(void) {
    key_init();
    key.state = KeyCommand;
    key.command = 0;
    key.bits = 0;
    return true;
}

void furi_hal_ibutton_onewire_write_bit(bool bit) {
    key_init();
    switch(key.state) {
    case KeyCommand:
        key.command |= (uint8_t)((bit ? 1u : 0u) << key.bits);
        if(++key.bits == 8) {
            key.bits = 0;
            switch(key.command) {
            case 0x33:
            case 0x0F:
                key.state = KeyReadRom;
                break;
            case 0xD1:
                key.state = KeyWriteFlag;
                break;
            case 0xD5:
                key.state = KeyWriteRom;
                break;
            default:
                key.state = KeyIgnore;
                break;
            }
            key.command = 0;
        }
        break;
    case KeyWriteFlag:
        /* RW1990.1: a 0 opens the ROM for writing, a 1 closes it again. */
        key.write_enabled = !bit;
        if(bit) {
            FURI_LOG_I(
                TAG,
                "RW1990 written: %02X %02X %02X %02X %02X %02X %02X %02X",
                key.rom[0],
                key.rom[1],
                key.rom[2],
                key.rom[3],
                key.rom[4],
                key.rom[5],
                key.rom[6],
                key.rom[7]);
        }
        key.state = KeyCommand;
        break;
    case KeyWriteRom:
        if(key.write_enabled) {
            /* Generation 1 stores each bit inverted. */
            const uint8_t mask = (uint8_t)(1u << (key.bits % 8));
            if(bit) {
                key.rom[key.bits / 8] &= (uint8_t)~mask;
            } else {
                key.rom[key.bits / 8] |= mask;
            }
        }
        if(++key.bits == 64) {
            key.bits = 0;
            key.state = KeyCommand; /* the closing flag command follows without a reset */
        }
        break;
    default:
        break;
    }
}

bool furi_hal_ibutton_onewire_read_bit(void) {
    key_init();
    if(key.state == KeyReadRom && key.bits < 64) {
        const bool bit = (key.rom[key.bits / 8] >> (key.bits % 8)) & 1;
        key.bits++;
        return bit;
    }
    return true; /* nobody pulls the line: 1 */
}

bool furi_hal_ibutton_read_rom(uint8_t rom[8]) {
    static unsigned polls;
    if(++polls % 5 != 0) {
        return false;
    }
    key_init();
    memcpy(rom, key.rom, sizeof(key.rom));
    return true;
}

void furi_hal_ibutton_init(void) {
}

void furi_hal_ibutton_pin_configure(void) {
}

void furi_hal_ibutton_pin_reset(void) {
    furi_hal_ibutton_slave_stop();
}

void furi_hal_ibutton_pin_write(const bool state) {
    UNUSED(state);
}

bool furi_hal_ibutton_pin_read(void) {
    return true;
}

static bool slave_running;

void furi_hal_ibutton_slave_start(FuriHalIbuttonEdgeCallback callback, void* context) {
    furi_check(callback);
    UNUSED(context);
    slave_running = true;
    FURI_LOG_I(TAG, "Emulating: waiting for a reader");
}

void furi_hal_ibutton_slave_stop(void) {
    if(slave_running) {
        slave_running = false;
        FURI_LOG_I(TAG, "Emulation stopped");
    }
}

uint32_t furi_hal_ibutton_time_us(void) {
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    return (uint32_t)((uint64_t)now.tv_sec * 1000000u + (uint64_t)now.tv_nsec / 1000u);
}
