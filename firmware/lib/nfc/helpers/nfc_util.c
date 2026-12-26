#include "nfc_util.h"

uint8_t nfc_util_even_parity32(uint32_t data) {
    data ^= data >> 16;
    data ^= data >> 8;
    data ^= data >> 4;
    data ^= data >> 2;
    data ^= data >> 1;
    return (uint8_t)(data & 1);
}

uint8_t nfc_util_even_parity8(uint8_t data) {
    return nfc_util_even_parity32(data);
}

uint8_t nfc_util_odd_parity8(uint8_t data) {
    return (uint8_t)(nfc_util_even_parity32(data) ^ 1);
}

void nfc_util_odd_parity(const uint8_t* src, uint8_t* dst, uint8_t len) {
    for(uint8_t i = 0; i < (len + 7) / 8; i++) dst[i] = 0;
    for(uint8_t i = 0; i < len; i++) {
        if(nfc_util_odd_parity8(src[i])) dst[i / 8] |= (uint8_t)(0x80 >> (i % 8));
    }
}
