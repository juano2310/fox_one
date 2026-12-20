#include "frame_codec.h"

enum {
    FrameStateMagic,
    FrameStateLengthLow,
    FrameStateLengthHigh,
    FrameStatePayload,
};

void frame_decoder_init(FrameDecoder* decoder, char* storage, size_t max_payload) {
    decoder->buffer = storage;
    decoder->capacity = max_payload;
    decoder->dropped_bytes = 0;
    decoder->oversize_frames = 0;
    frame_decoder_reset(decoder);
}

void frame_decoder_reset(FrameDecoder* decoder) {
    decoder->state = FrameStateMagic;
    decoder->expected = 0;
    decoder->received = 0;
}

bool frame_decoder_busy(const FrameDecoder* decoder) {
    return decoder->state != FrameStateMagic;
}

void frame_decoder_feed(FrameDecoder* decoder, const uint8_t* data, size_t length, FrameCallback callback, void* context) {
    for(size_t i = 0; i < length; i++) {
        const uint8_t byte = data[i];
        switch(decoder->state) {
        case FrameStateMagic:
            if(byte == FRAME_MAGIC) {
                decoder->state = FrameStateLengthLow;
            } else {
                decoder->dropped_bytes++;
            }
            break;
        case FrameStateLengthLow:
            decoder->expected = byte;
            decoder->state = FrameStateLengthHigh;
            break;
        case FrameStateLengthHigh:
            decoder->expected |= (size_t)byte << 8;
            decoder->received = 0;
            if(decoder->expected > decoder->capacity) {
                /* Too long to be one of ours: look for the next frame start. */
                decoder->oversize_frames++;
                decoder->state = FrameStateMagic;
            } else if(decoder->expected == 0) {
                decoder->state = FrameStateMagic;
            } else {
                decoder->state = FrameStatePayload;
            }
            break;
        default:
            decoder->buffer[decoder->received++] = (char)byte;
            if(decoder->received == decoder->expected) {
                decoder->buffer[decoder->received] = '\0';
                decoder->state = FrameStateMagic;
                if(callback) {
                    callback(decoder->buffer, decoder->received, context);
                }
            }
            break;
        }
    }
}

bool frame_encode_header(uint8_t header[FRAME_HEADER_SIZE], size_t payload_length) {
    if(payload_length == 0 || payload_length > 0xFFFF) {
        return false;
    }
    header[0] = FRAME_MAGIC;
    header[1] = (uint8_t)(payload_length & 0xFF);
    header[2] = (uint8_t)((payload_length >> 8) & 0xFF);
    return true;
}
