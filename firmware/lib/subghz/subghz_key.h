#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Sub-GHz static keys: decoding from, and encoding to, radio pulse timings,
 * and the .sub key file. One protocol so far, Princeton (PT2262, EV1527 and
 * the many remotes, sockets and sensors built on them).
 *
 * Timings are signed microseconds: positive = carrier on, negative = off.
 */
#define SUBGHZ_PROTOCOL_PRINCETON "Princeton"
#define SUBGHZ_PRESET_OOK650 "FuriHalSubGhzPresetOok650Async"

typedef struct {
    char protocol[16];
    uint64_t key;
    uint8_t bits;
    uint32_t te; /* the base pulse width, microseconds */
    uint32_t frequency; /* Hz */
} SubGhzKey;

typedef struct {
    uint8_t state;
    uint8_t bit_count;
    uint64_t data;
    uint32_t te_last;
    uint32_t te_sum;
    uint64_t last_data; /* the frame before this one, to ask for two alike */
    uint8_t last_bits;
} SubGhzPrincetonDecoder;

void subghz_princeton_decoder_reset(SubGhzPrincetonDecoder* decoder);

/**
 * Feed one pulse. Returns true when the same key has been seen in two frames
 * running; `key` then holds protocol, key, bits and te (frequency untouched).
 */
bool subghz_princeton_decoder_feed(SubGhzPrincetonDecoder* decoder, bool level, uint32_t duration, SubGhzKey* key);

/** Timings in one frame of a key, or 0 if the key cannot be encoded. */
size_t subghz_key_frame_size(const SubGhzKey* key);
/** Write one frame (the bits, then the sync pulse and its gap). Returns the count written, 0 on error. */
size_t subghz_key_encode(const SubGhzKey* key, int32_t* timings, size_t max);

bool subghz_key_save(const SubGhzKey* key, const char* path);
bool subghz_key_load(SubGhzKey* key, const char* path);

#ifdef __cplusplus
}
#endif
