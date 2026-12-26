#include "maxim_crc.h"

uint8_t maxim_crc8(const uint8_t* data, const uint8_t data_size, const uint8_t crc_init) {
    uint8_t crc = crc_init;
    for(uint8_t i = 0; i < data_size; i++) {
        uint8_t byte = data[i];
        for(int bit = 0; bit < 8; bit++) {
            const uint8_t mix = (crc ^ byte) & 0x01;
            crc >>= 1;
            if(mix) {
                crc ^= 0x8C; /* the polynomial, bit-reversed */
            }
            byte >>= 1;
        }
    }
    return crc;
}
