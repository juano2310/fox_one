#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "tools/t5577.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * EM4100 (EM4102, TK4100): the most common 125 kHz read-only tag. It repeats
 * 64 Manchester-coded bits at 64 carrier cycles per bit: nine 1s, ten rows of
 * four data bits with a parity bit, four column parity bits and a 0.
 */
#define EM4100_DATA_SIZE 5
#define EM4100_HALF_BIT_US 256

typedef struct {
    uint64_t halves_high; /* the last 128 half-bit levels, oldest at the top */
    uint64_t halves_low;
    uint16_t halves_seen;
} Em4100Decoder;

void em4100_decoder_reset(Em4100Decoder* decoder);
/** Feed one level and how long it lasted. True when a tag with good parity was read. */
bool em4100_decoder_feed(Em4100Decoder* decoder, bool level, uint32_t duration_us, uint8_t data[EM4100_DATA_SIZE]);

/**
 * The same at another data rate: `clock_per_bit` is 64 (EM4100, the usual),
 * 32 (Flipper's "EM4100/32") or 16 ("EM4100/16"); a half bit lasts
 * clock_per_bit * 4 us at 125 kHz.
 */
bool em4100_decoder_feed_clocked(
    Em4100Decoder* decoder,
    uint8_t clock_per_bit,
    bool level,
    uint32_t duration_us,
    uint8_t data[EM4100_DATA_SIZE]);

/** The 64-bit frame of a tag (header, data, parity, stop). */
uint64_t em4100_encode(const uint8_t data[EM4100_DATA_SIZE]);
/** Check a 64-bit frame and take the data out of it. */
bool em4100_decode_frame(uint64_t frame, uint8_t data[EM4100_DATA_SIZE]);
/** Timings of one frame at a data rate (see em4100_decoder_feed_clocked). */
size_t em4100_encode_timings_clocked(
    const uint8_t data[EM4100_DATA_SIZE],
    uint8_t clock_per_bit,
    int32_t* timings,
    size_t max);
/**
 * What makes a T5577 answer as this EM4100 tag (Flipper's write data):
 * block 0 = Manchester, the data rate, two blocks; blocks 1 and 2 = the frame.
 */
void em4100_to_t5577(const uint8_t data[EM4100_DATA_SIZE], uint8_t clock_per_bit, LFRFIDT5577* t5577);
/** One frame as Manchester timings (signed microseconds, runs merged). Returns the count. */
size_t em4100_encode_timings(const uint8_t data[EM4100_DATA_SIZE], int32_t* timings, size_t max);

bool em4100_save(const uint8_t data[EM4100_DATA_SIZE], const char* path);
bool em4100_load(uint8_t data[EM4100_DATA_SIZE], const char* path);

#ifdef __cplusplus
}
#endif
