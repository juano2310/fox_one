#include <string.h>

#include <furi_hal_ibutton.h>

/* A pretend DS1990A that is "touched" on the fifth poll. */
bool furi_hal_ibutton_read_rom(uint8_t rom[8]) {
    static const uint8_t key[8] = {0x01, 0xDE, 0xAD, 0xBE, 0xEF, 0x00, 0x00, 0x1B};
    static unsigned polls;
    if(++polls % 5 != 0) {
        return false;
    }
    memcpy(rom, key, sizeof(key));
    return true;
}
