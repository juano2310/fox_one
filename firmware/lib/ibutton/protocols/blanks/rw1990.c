#include "rw1990.h"

/* Commands and timings of the RW1990 blanks (facts from their datasheets, as
 * Flipper uses them). The ROM is written bit by bit, each bit followed by a
 * 5 ms programming pause; generation 1 stores the inverted bits. */

#define RW1990_1_CMD_WRITE_RECORD_FLAG 0xD1
#define RW1990_2_CMD_WRITE_RECORD_FLAG 0x1D
#define RW1990_CMD_WRITE_ROM 0xD5
#define RW1990_CMD_READ_ROM 0x33

#define RW1990_BIT_PROGRAM_US 5000
#define RW1990_BYTE_PAUSE_US 30000
#define RW1990_FLAG_PAUSE_US 5000
#define RW1990_LOCK_PAUSE_US 10000

static void rw1990_write_byte(OneWireHost* host, uint8_t value) {
    for(int bit = 0; bit < 8; bit++) {
        onewire_host_write_bit(host, (value >> bit) & 1);
        onewire_host_delay_us(host, RW1990_BIT_PROGRAM_US);
    }
}

static bool rw1990_read_and_compare(OneWireHost* host, const uint8_t* data, size_t data_size) {
    if(!onewire_host_reset(host)) {
        return false;
    }
    onewire_host_write(host, RW1990_CMD_READ_ROM);
    for(size_t i = 0; i < data_size; i++) {
        if(onewire_host_read(host) != data[i]) {
            return false;
        }
    }
    return true;
}

/* flag_command + unlock bit; WRITE ROM; the bytes (inverted or not);
 * flag_command + lock bit; then read back. */
static bool rw1990_write(
    OneWireHost* host,
    uint8_t flag_command,
    bool unlock_bit,
    bool inverted,
    const uint8_t* data,
    size_t data_size) {
    onewire_host_set_timings_default(host);

    onewire_host_reset(host);
    onewire_host_write(host, flag_command);
    onewire_host_delay_us(host, 10);
    onewire_host_write_bit(host, unlock_bit);
    onewire_host_delay_us(host, RW1990_FLAG_PAUSE_US);

    onewire_host_reset(host);
    onewire_host_write(host, RW1990_CMD_WRITE_ROM);
    for(size_t i = 0; i < data_size; i++) {
        rw1990_write_byte(host, inverted ? (uint8_t)~data[i] : data[i]);
        onewire_host_delay_us(host, RW1990_BYTE_PAUSE_US);
    }

    onewire_host_write(host, flag_command);
    onewire_host_write_bit(host, !unlock_bit);
    onewire_host_delay_us(host, RW1990_LOCK_PAUSE_US);

    return rw1990_read_and_compare(host, data, data_size);
}

bool rw1990_write_v1(OneWireHost* host, const uint8_t* data, size_t data_size) {
    return rw1990_write(host, RW1990_1_CMD_WRITE_RECORD_FLAG, false, true, data, data_size);
}

bool rw1990_write_v2(OneWireHost* host, const uint8_t* data, size_t data_size) {
    return rw1990_write(host, RW1990_2_CMD_WRITE_RECORD_FLAG, true, false, data, data_size);
}
