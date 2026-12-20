#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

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

/** The 64-bit frame of a tag (header, data, parity, stop). */
uint64_t em4100_encode(const uint8_t data[EM4100_DATA_SIZE]);
/** One frame as Manchester timings (signed microseconds, runs merged). Returns the count. */
size_t em4100_encode_timings(const uint8_t data[EM4100_DATA_SIZE], int32_t* timings, size_t max);

bool em4100_save(const uint8_t data[EM4100_DATA_SIZE], const char* path);
bool em4100_load(uint8_t data[EM4100_DATA_SIZE], const char* path);

#ifdef __cplusplus
}
#endif
