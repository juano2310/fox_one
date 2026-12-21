#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <toolbox/bit_buffer.h>

#ifdef __cplusplus
extern "C" {
#endif

#define ISO14443_CRC_SIZE sizeof(uint16_t)

typedef enum {
    Iso14443CrcTypeA,
    Iso14443CrcTypeB,
} Iso14443CrcType;

/** Append the CRC of the buffer's bytes, low byte first. */
void iso14443_crc_append(Iso14443CrcType type, BitBuffer* buf);
/** Do the last two bytes hold the CRC of the ones before? */
bool iso14443_crc_check(Iso14443CrcType type, const BitBuffer* buf);
/** Drop the last two bytes. */
void iso14443_crc_trim(BitBuffer* buf);

/** Fox One: the CRC of a plain byte array. */
uint16_t iso14443_crc_calculate(Iso14443CrcType type, const uint8_t* data, size_t length);

#ifdef __cplusplus
}
#endif
