#include "em4100.h"

#include <string.h>

#include <flipper_format/flipper_format.h>

#define HEADER_MASK 0xFF80000000000000ull /* nine 1s */

void em4100_decoder_reset(Em4100Decoder* decoder) {
    memset(decoder, 0, sizeof(*decoder));
}

uint64_t em4100_encode(const uint8_t data[EM4100_DATA_SIZE]) {
    uint64_t frame = 0x1FF; /* header */
    uint8_t columns = 0;
    for(int nibble_index = 0; nibble_index < 10; nibble_index++) {
        const uint8_t byte = data[nibble_index / 2];
        const uint8_t nibble = (nibble_index % 2 == 0) ? (byte >> 4) : (byte & 0x0F);
        const uint8_t parity = (uint8_t)((nibble ^ (nibble >> 1) ^ (nibble >> 2) ^ (nibble >> 3)) & 1);
        frame = (frame << 5) | ((uint64_t)nibble << 1) | parity;
        columns ^= nibble;
    }
    return (frame << 5) | ((uint64_t)columns << 1); /* column parity, stop bit 0 */
}

bool em4100_decode_frame(uint64_t frame, uint8_t data[EM4100_DATA_SIZE]) {
    if((frame & HEADER_MASK) != HEADER_MASK || (frame & 1) != 0) {
        return false;
    }
    uint8_t columns = 0;
    uint8_t out[EM4100_DATA_SIZE] = {0};
    for(int nibble_index = 0; nibble_index < 10; nibble_index++) {
        const uint8_t row = (uint8_t)((frame >> (50 - 5 * nibble_index)) & 0x1F);
        const uint8_t nibble = row >> 1;
        if(((nibble ^ (nibble >> 1) ^ (nibble >> 2) ^ (nibble >> 3) ^ row) & 1) != 0) {
            return false;
        }
        columns ^= nibble;
        out[nibble_index / 2] = (uint8_t)((out[nibble_index / 2] << 4) | nibble);
    }
    if(columns != ((frame >> 1) & 0x0F)) {
        return false;
    }
    memcpy(data, out, EM4100_DATA_SIZE);
    return true;
}

/* Turn the last 128 half-bits into 64 bits. Each bit must be two different
 * halves; `one_is_high_low` says which order means 1 (it depends on the
 * polarity of the demodulator, so both are tried). */
static bool halves_to_frame(const Em4100Decoder* decoder, bool one_is_high_low, uint64_t* frame) {
    uint64_t value = 0;
    for(int bit = 0; bit < 64; bit++) {
        const int shift = 126 - bit * 2;
        const uint64_t word = shift >= 64 ? decoder->halves_high >> (shift - 64) : decoder->halves_low >> shift;
        const unsigned pair = (unsigned)(word & 3);
        if(pair == 0 || pair == 3) {
            return false;
        }
        value = (value << 1) | ((pair == 2) == one_is_high_low ? 1u : 0u);
    }
    *frame = value;
    return true;
}

static bool push_half(Em4100Decoder* decoder, bool level, uint8_t data[EM4100_DATA_SIZE]) {
    decoder->halves_high = (decoder->halves_high << 1) | (decoder->halves_low >> 63);
    decoder->halves_low = (decoder->halves_low << 1) | (level ? 1u : 0u);
    if(decoder->halves_seen < 128) {
        decoder->halves_seen++;
        if(decoder->halves_seen < 128) {
            return false;
        }
    }
    uint64_t frame;
    return (halves_to_frame(decoder, true, &frame) && em4100_decode_frame(frame, data)) ||
           (halves_to_frame(decoder, false, &frame) && em4100_decode_frame(frame, data));
}

bool em4100_decoder_feed(Em4100Decoder* decoder, bool level, uint32_t duration_us, uint8_t data[EM4100_DATA_SIZE]) {
    return em4100_decoder_feed_clocked(decoder, 64, level, duration_us, data);
}

bool em4100_decoder_feed_clocked(
    Em4100Decoder* decoder,
    uint8_t clock_per_bit,
    bool level,
    uint32_t duration_us,
    uint8_t data[EM4100_DATA_SIZE]) {
    /* A level lasts one or two half-bits; anything else is not this tag. */
    const uint32_t half = (uint32_t)clock_per_bit * 4u;
    unsigned halves = 0;
    if(duration_us > half / 2 && duration_us <= half + half / 2) {
        halves = 1;
    } else if(duration_us > half + half / 2 && duration_us <= half * 2 + half / 2) {
        halves = 2;
    } else {
        em4100_decoder_reset(decoder);
        return false;
    }
    bool found = false;
    for(unsigned i = 0; i < halves; i++) {
        found = push_half(decoder, level, data) || found;
    }
    if(found) {
        em4100_decoder_reset(decoder);
    }
    return found;
}

size_t em4100_encode_timings(const uint8_t data[EM4100_DATA_SIZE], int32_t* timings, size_t max) {
    return em4100_encode_timings_clocked(data, 64, timings, max);
}

size_t em4100_encode_timings_clocked(const uint8_t data[EM4100_DATA_SIZE], uint8_t clock_per_bit, int32_t* timings, size_t max) {
    const int32_t half_us = (int32_t)clock_per_bit * 4;
    const uint64_t frame = em4100_encode(data);
    size_t count = 0;
    for(int half = 0; half < 128; half++) {
        const bool bit = (frame >> (63 - half / 2)) & 1;
        const bool level = (half % 2 == 0) ? bit : !bit; /* 1 = high then low */
        const int32_t step = level ? half_us : -half_us;
        if(count > 0 && (timings[count - 1] > 0) == level) {
            timings[count - 1] += step;
        } else {
            if(count >= max) {
                return 0;
            }
            timings[count++] = step;
        }
    }
    return count;
}

bool em4100_save(const uint8_t data[EM4100_DATA_SIZE], const char* path) {
    FlipperFormat* file = flipper_format_alloc();
    if(!file) {
        return false;
    }
    const bool ok = flipper_format_write_header(file, "Flipper RFID key", 1) &&
                    flipper_format_write_string(file, "Key type", "EM4100") &&
                    flipper_format_write_hex(file, "Data", data, EM4100_DATA_SIZE) && flipper_format_save(file, path);
    flipper_format_free(file);
    return ok;
}

bool em4100_load(uint8_t data[EM4100_DATA_SIZE], const char* path) {
    FlipperFormat* file = flipper_format_alloc();
    if(!file) {
        return false;
    }
    char text[24];
    uint32_t version = 0;
    const bool ok = flipper_format_load(file, path) && flipper_format_read_header(file, text, sizeof(text), &version) &&
                    strcmp(text, "Flipper RFID key") == 0 && version == 1 &&
                    flipper_format_read_string(file, "Key type", text, sizeof(text)) && strcmp(text, "EM4100") == 0 &&
                    flipper_format_read_hex(file, "Data", data, EM4100_DATA_SIZE);
    flipper_format_free(file);
    return ok;
}

void em4100_to_t5577(const uint8_t data[EM4100_DATA_SIZE], uint8_t clock_per_bit, LFRFIDT5577* t5577) {
    uint32_t bitrate = LFRFID_T5577_BITRATE_RF_64;
    if(clock_per_bit == 32) {
        bitrate = LFRFID_T5577_BITRATE_RF_32;
    } else if(clock_per_bit == 16) {
        bitrate = LFRFID_T5577_BITRATE_RF_16;
    }
    const uint64_t frame = em4100_encode(data);
    t5577->block[0] = LFRFID_T5577_MODULATION_MANCHESTER | bitrate | (2u << LFRFID_T5577_MAXBLOCK_SHIFT);
    t5577->block[1] = (uint32_t)(frame >> 32);
    t5577->block[2] = (uint32_t)frame;
    t5577->blocks_to_write = 3;
}
