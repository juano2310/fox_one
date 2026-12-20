#include <furi.h>
#include <furi_hal_rfid.h>

#include <lfrfid/em4100.h>

/* A pretend reader: half a second after the field comes on, an EM4100 tag
 * with the number 01 23 45 67 89 "is held to it" and repeats its frame. */

#define SIM_TAG_DELAY_MS 500u

static bool reading;
static uint32_t read_started;
static int32_t frame[130];
static size_t frame_size;
static size_t frame_position;

bool furi_hal_rfid_read_start(void) {
    static const uint8_t tag[EM4100_DATA_SIZE] = {0x01, 0x23, 0x45, 0x67, 0x89};
    frame_size = em4100_encode_timings(tag, frame, COUNT_OF(frame));
    frame_position = 0;
    reading = true;
    read_started = furi_get_tick();
    return true;
}

size_t furi_hal_rfid_read(int32_t* timings, size_t max, uint32_t timeout_ms) {
    furi_delay_ms(timeout_ms < 10 ? timeout_ms : 10);
    if(!reading || furi_get_tick() - read_started < SIM_TAG_DELAY_MS) {
        return 0;
    }
    /* About 10 ms of signal per call, like the real thing. */
    const size_t count = max < 30 ? max : 30;
    for(size_t i = 0; i < count; i++) {
        timings[i] = frame[frame_position];
        frame_position = (frame_position + 1) % frame_size;
    }
    return count;
}

void furi_hal_rfid_read_stop(void) {
    reading = false;
}
