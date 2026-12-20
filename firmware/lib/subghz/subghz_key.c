#include "subghz_key.h"

#include <stdio.h>
#include <string.h>

#include <flipper_format/flipper_format.h>

/* Princeton timing, as in flipperzero-firmware: a short pulse is one TE, a
 * long one three. Bit 0 is short-on long-off, bit 1 is long-on short-off, and
 * a frame ends with a short pulse and a gap of about 30 TE. */
#define TE_SHORT 390u
#define TE_LONG 1170u
#define TE_DELTA 300u
#define BITS_MIN 24u
#define BITS_MAX 32u
#define GUARD_TE 30u
#define TE_MIN 100u
#define TE_MAX 1200u

enum {
    StateReset,
    StateSaveDuration,
    StateCheckDuration,
};

static bool is_near(uint32_t value, uint32_t target, uint32_t delta) {
    return (value > target ? value - target : target - value) < delta;
}

void subghz_princeton_decoder_reset(SubGhzPrincetonDecoder* decoder) {
    memset(decoder, 0, sizeof(*decoder));
}

bool subghz_princeton_decoder_feed(SubGhzPrincetonDecoder* decoder, bool level, uint32_t duration, SubGhzKey* key) {
    bool found = false;
    switch(decoder->state) {
    case StateReset:
        /* A frame is recognised by the gap before it. */
        if(!level && is_near(duration, TE_SHORT * 36, TE_DELTA * 36)) {
            decoder->state = StateSaveDuration;
            decoder->data = 0;
            decoder->bit_count = 0;
            decoder->te_sum = 0;
        }
        break;
    case StateSaveDuration:
        if(level) {
            decoder->te_last = duration;
            decoder->te_sum += duration;
            decoder->state = StateCheckDuration;
        }
        break;
    case StateCheckDuration:
        if(level) {
            decoder->state = StateReset;
            break;
        }
        if(duration >= TE_LONG * 2) {
            /* The gap: the pulse just before it was the sync pulse, not a bit. */
            decoder->state = StateSaveDuration;
            if(decoder->bit_count >= BITS_MIN && decoder->bit_count <= BITS_MAX) {
                if(decoder->last_bits == decoder->bit_count && decoder->last_data == decoder->data) {
                    memset(key, 0, offsetof(SubGhzKey, frequency));
                    strcpy(key->protocol, SUBGHZ_PROTOCOL_PRINCETON);
                    key->key = decoder->data;
                    key->bits = decoder->bit_count;
                    /* Every bit is 4 TE long and the sync pulse is one more. */
                    key->te = decoder->te_sum / ((uint32_t)decoder->bit_count * 4 + 1);
                    found = true;
                }
                decoder->last_data = decoder->data;
                decoder->last_bits = decoder->bit_count;
            } else {
                decoder->last_bits = 0;
            }
            decoder->data = 0;
            decoder->bit_count = 0;
            decoder->te_sum = 0;
            break;
        }
        decoder->te_sum += duration;
        if(is_near(decoder->te_last, TE_SHORT, TE_DELTA) && is_near(duration, TE_LONG, TE_DELTA * 3)) {
            decoder->data <<= 1;
            decoder->bit_count++;
            decoder->state = StateSaveDuration;
        } else if(is_near(decoder->te_last, TE_LONG, TE_DELTA * 3) && is_near(duration, TE_SHORT, TE_DELTA)) {
            decoder->data = (decoder->data << 1) | 1;
            decoder->bit_count++;
            decoder->state = StateSaveDuration;
        } else {
            decoder->state = StateReset;
            decoder->last_bits = 0;
        }
        if(decoder->bit_count > BITS_MAX) {
            decoder->state = StateReset;
            decoder->last_bits = 0;
        }
        break;
    default:
        decoder->state = StateReset;
        break;
    }
    return found;
}

static bool key_is_encodable(const SubGhzKey* key) {
    return strcmp(key->protocol, SUBGHZ_PROTOCOL_PRINCETON) == 0 && key->bits >= 1 && key->bits <= 64 &&
           key->te >= TE_MIN && key->te <= TE_MAX;
}

size_t subghz_key_frame_size(const SubGhzKey* key) {
    return key_is_encodable(key) ? (size_t)key->bits * 2 + 2 : 0;
}

size_t subghz_key_encode(const SubGhzKey* key, int32_t* timings, size_t max) {
    const size_t size = subghz_key_frame_size(key);
    if(size == 0 || size > max) {
        return 0;
    }
    const int32_t te = (int32_t)key->te;
    size_t count = 0;
    for(int bit = key->bits - 1; bit >= 0; bit--) {
        const bool one = (key->key >> bit) & 1;
        timings[count++] = one ? te * 3 : te;
        timings[count++] = one ? -te : -te * 3;
    }
    timings[count++] = te;
    timings[count++] = -te * (int32_t)GUARD_TE;
    return count;
}

/* The key is stored as eight bytes, most significant first, as Flipper does. */
bool subghz_key_save(const SubGhzKey* key, const char* path) {
    if(!key_is_encodable(key)) {
        return false;
    }
    FlipperFormat* file = flipper_format_alloc();
    if(!file) {
        return false;
    }
    uint8_t bytes[8];
    for(int i = 0; i < 8; i++) {
        bytes[i] = (uint8_t)(key->key >> (56 - 8 * i));
    }
    const bool ok = flipper_format_write_header(file, "Flipper SubGhz Key File", 1) &&
                    flipper_format_write_uint32(file, "Frequency", key->frequency) &&
                    flipper_format_write_string(file, "Preset", SUBGHZ_PRESET_OOK650) &&
                    flipper_format_write_string(file, "Protocol", key->protocol) &&
                    flipper_format_write_uint32(file, "Bit", key->bits) &&
                    flipper_format_write_hex(file, "Key", bytes, sizeof(bytes)) &&
                    flipper_format_write_uint32(file, "TE", key->te) && flipper_format_save(file, path);
    flipper_format_free(file);
    return ok;
}

bool subghz_key_load(SubGhzKey* key, const char* path) {
    FlipperFormat* file = flipper_format_alloc();
    if(!file) {
        return false;
    }
    char text[40];
    uint32_t version = 0;
    uint32_t bits = 0;
    uint8_t bytes[8];
    memset(key, 0, sizeof(*key));
    bool ok = flipper_format_load(file, path) && flipper_format_read_header(file, text, sizeof(text), &version) &&
              strcmp(text, "Flipper SubGhz Key File") == 0 && version == 1 &&
              flipper_format_read_uint32(file, "Frequency", &key->frequency) &&
              flipper_format_read_string(file, "Preset", text, sizeof(text)) &&
              /* Other presets are other modulations, which this radio setup does not send. */
              strcmp(text, SUBGHZ_PRESET_OOK650) == 0 &&
              flipper_format_read_string(file, "Protocol", key->protocol, sizeof(key->protocol)) &&
              flipper_format_read_uint32(file, "Bit", &bits) && bits <= 64 &&
              flipper_format_read_hex(file, "Key", bytes, sizeof(bytes)) &&
              flipper_format_read_uint32(file, "TE", &key->te);
    if(ok) {
        key->bits = (uint8_t)bits;
        for(int i = 0; i < 8; i++) {
            key->key = (key->key << 8) | bytes[i];
        }
        ok = key_is_encodable(key);
    }
    flipper_format_free(file);
    return ok;
}
