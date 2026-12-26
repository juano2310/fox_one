#include "tm2004.h"

/* WRITE ROM from address 0; per byte: send it, read the blank's echo, wait,
 * send a 1 as the programming pulse, wait for programming, read the stored
 * byte back. */

#define TM2004_CMD_WRITE_ROM 0x3C
#define TM2004_ECHO_PAUSE_US 600
#define TM2004_PROGRAM_US 50000

bool tm2004_write(OneWireHost* host, const uint8_t* data, size_t data_size) {
    onewire_host_set_timings_default(host);

    onewire_host_reset(host);
    onewire_host_write(host, TM2004_CMD_WRITE_ROM);
    onewire_host_write(host, 0x00); /* address, low then high */
    onewire_host_write(host, 0x00);

    for(size_t i = 0; i < data_size; i++) {
        onewire_host_write(host, data[i]);
        (void)onewire_host_read(host); /* the echo (its CRC is not checked, as on Flipper) */
        onewire_host_delay_us(host, TM2004_ECHO_PAUSE_US);
        onewire_host_write_bit(host, true);
        onewire_host_delay_us(host, TM2004_PROGRAM_US);
        if(onewire_host_read(host) != data[i]) {
            return false;
        }
    }
    return true;
}
