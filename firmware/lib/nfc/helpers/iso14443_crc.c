#include "iso14443_crc.h"

/* ISO/IEC 14443-3 CRC: polynomial x^16 + x^12 + x^5 + 1, reflected; type A
 * starts at 0x6363, type B at 0xFFFF and is inverted at the end. */
uint16_t iso14443_crc_calculate(Iso14443CrcType type, const uint8_t* data, size_t length) {
    uint16_t crc = type == Iso14443CrcTypeA ? 0x6363 : 0xFFFF;
    for(size_t i = 0; i < length; i++) {
        crc ^= data[i];
        for(int bit = 0; bit < 8; bit++) {
            crc = (crc & 1) ? (uint16_t)((crc >> 1) ^ 0x8408) : (uint16_t)(crc >> 1);
        }
    }
    return type == Iso14443CrcTypeA ? crc : (uint16_t)~crc;
}

void iso14443_crc_append(Iso14443CrcType type, BitBuffer* buf) {
    const uint16_t crc =
        iso14443_crc_calculate(type, bit_buffer_get_data(buf), bit_buffer_get_size_bytes(buf));
    bit_buffer_append_byte(buf, (uint8_t)crc);
    bit_buffer_append_byte(buf, (uint8_t)(crc >> 8));
}

bool iso14443_crc_check(Iso14443CrcType type, const BitBuffer* buf) {
    const size_t size = bit_buffer_get_size_bytes(buf);
    if(size < ISO14443_CRC_SIZE + 1 || bit_buffer_has_partial_byte(buf)) return false;
    const uint8_t* data = bit_buffer_get_data(buf);
    const uint16_t crc = iso14443_crc_calculate(type, data, size - 2);
    return data[size - 2] == (uint8_t)crc && data[size - 1] == (uint8_t)(crc >> 8);
}

void iso14443_crc_trim(BitBuffer* buf) {
    const size_t size = bit_buffer_get_size_bytes(buf);
    if(size >= ISO14443_CRC_SIZE) bit_buffer_set_size_bytes(buf, size - ISO14443_CRC_SIZE);
}
