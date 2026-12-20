#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Link framing, as in docs/PROTOCOL.md at the repository root:
 *
 *     0xF1 | length lo | length hi | payload (one UTF-8 JSON object)
 *
 * Plain C with no RTOS dependency.
 */
#define FRAME_MAGIC 0xF1
#define FRAME_HEADER_SIZE 3

/** Called for each complete frame. The payload is NUL-terminated and may be modified. */
typedef void (*FrameCallback)(char* payload, size_t length, void* context);

typedef struct {
    char* buffer;
    size_t capacity; /* largest payload accepted; the buffer holds one byte more */
    size_t expected;
    size_t received;
    uint8_t state;
    uint32_t dropped_bytes;
    uint32_t oversize_frames;
} FrameDecoder;

/** `storage` must hold `max_payload + 1` bytes. */
void frame_decoder_init(FrameDecoder* decoder, char* storage, size_t max_payload);
void frame_decoder_reset(FrameDecoder* decoder);

/** True while a frame has started arriving and is not complete yet. A link
 * that stays quiet in this state lost the rest: reset the decoder, or the
 * next frame's bytes would be taken as the end of this one. */
bool frame_decoder_busy(const FrameDecoder* decoder);

/** Feed received bytes; `callback` runs once per complete frame found in them. */
void frame_decoder_feed(FrameDecoder* decoder, const uint8_t* data, size_t length, FrameCallback callback, void* context);

/** Fill in the header for a payload of `payload_length` bytes. Returns false if it is too long for a frame. */
bool frame_encode_header(uint8_t header[FRAME_HEADER_SIZE], size_t payload_length);

#ifdef __cplusplus
}
#endif
