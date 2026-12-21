#include <furi.h>
#include <furi_hal_rfid.h>

#include <lfrfid/em4100.h>
#include <lfrfid/tools/t5577.h>

/* A pretend reader. Half a second after the field comes on, a T5577 "is held
 * to it". The tag starts programmed as the EM4100 tag 01 23 45 67 89 and
 * answers with whatever its blocks say (Manchester, RF/16, /32 or /64, two
 * blocks: an EM4100 frame); writes sent with furi_hal_rfid_modulate are
 * decoded and change its blocks, so a written tag reads back. */

#define TAG "FuriHalRfid"
#define SIM_TAG_DELAY_MS 500u

static uint32_t tag_blocks[LFRFID_T5577_BLOCK_COUNT];
static bool tag_ready;

static bool field_is_on;
static uint32_t field_started;

static bool reading; /* Fox read API */
static int32_t frame[260];
static size_t frame_size;
static size_t frame_position;

static FuriThread* capture_thread;
static volatile bool capture_running;
static FuriHalRfidReadCaptureCallback capture_callback;
static void* capture_context;

static void tag_init(void) {
    if(tag_ready) {
        return;
    }
    static const uint8_t data[EM4100_DATA_SIZE] = {0x01, 0x23, 0x45, 0x67, 0x89};
    LFRFIDT5577 t5577 = {0};
    em4100_to_t5577(data, 64, &t5577);
    for(size_t i = 0; i < t5577.blocks_to_write; i++) {
        tag_blocks[i] = t5577.block[i];
    }
    tag_ready = true;
}

/* What the tag sends, from its configuration block. */
static void tag_frame(void) {
    tag_init();
    frame_size = 0;
    frame_position = 0;
    const uint32_t config = tag_blocks[0];
    const uint32_t modulation = config & 0x0001F000u;
    const uint32_t max_block = (config >> LFRFID_T5577_MAXBLOCK_SHIFT) & 7u;
    if(modulation != LFRFID_T5577_MODULATION_MANCHESTER || max_block != 2) {
        return; /* not something this simulation can answer with */
    }
    uint8_t clock_per_bit = 0;
    switch(config & 0x001C0000u) {
    case LFRFID_T5577_BITRATE_RF_64:
        clock_per_bit = 64;
        break;
    case LFRFID_T5577_BITRATE_RF_32:
        clock_per_bit = 32;
        break;
    case LFRFID_T5577_BITRATE_RF_16:
        clock_per_bit = 16;
        break;
    default:
        return;
    }
    uint8_t data[EM4100_DATA_SIZE];
    const uint64_t bits = (uint64_t)tag_blocks[1] << 32 | tag_blocks[2];
    if(em4100_decode_frame(bits, data)) {
        frame_size = em4100_encode_timings_clocked(data, clock_per_bit, frame, COUNT_OF(frame));
    }
}

static bool tag_in_field(void) {
    return field_is_on && furi_get_tick() - field_started >= SIM_TAG_DELAY_MS && frame_size > 0;
}

static void field_on(void) {
    if(!field_is_on) {
        field_is_on = true;
        field_started = furi_get_tick();
        tag_frame();
    }
}

static void stop_capture(void) {
    if(capture_thread) {
        capture_running = false;
        furi_thread_join(capture_thread);
        furi_thread_free(capture_thread);
        capture_thread = NULL;
    }
}

/* ---- Flipper's API ---- */

void furi_hal_rfid_init(void) {
    furi_hal_rfid_pins_reset();
}

void furi_hal_rfid_pins_reset(void) {
    stop_capture();
    reading = false;
    field_is_on = false;
}

void furi_hal_rfid_pin_pull_release(void) {
}

void furi_hal_rfid_pin_pull_pulldown(void) {
}

void furi_hal_rfid_tim_read_start(float freq, float duty_cycle) {
    UNUSED(duty_cycle);
    if(freq < 123000.0f || freq > 127000.0f) {
        FURI_LOG_W(TAG, "The EM4095 runs at 125 kHz; %.0f Hz is not possible", (double)freq);
    }
    field_on();
}

void furi_hal_rfid_tim_read_pause(void) {
}

void furi_hal_rfid_tim_read_continue(void) {
}

void furi_hal_rfid_tim_read_stop(void) {
    field_is_on = false;
}

static int32_t capture_worker(void* context) {
    UNUSED(context);
    while(capture_running) {
        furi_delay_ms(10);
        if(!tag_in_field()) {
            continue;
        }
        /* About 10 ms of signal per pass, like the real thing. */
        uint32_t sent_us = 0;
        while(sent_us < 10000 && capture_running) {
            const int32_t t = frame[frame_position];
            frame_position = (frame_position + 1) % frame_size;
            const uint32_t duration = (uint32_t)(t > 0 ? t : -t);
            capture_callback(t > 0, duration, capture_context);
            sent_us += duration;
        }
    }
    return 0;
}

void furi_hal_rfid_tim_read_capture_start(FuriHalRfidReadCaptureCallback callback, void* context) {
    furi_check(callback);
    stop_capture();
    capture_callback = callback;
    capture_context = context;
    capture_running = true;
    capture_thread = furi_thread_alloc_ex("RfidCapture", 3 * 1024, capture_worker, NULL);
    furi_thread_start(capture_thread);
}

void furi_hal_rfid_tim_read_capture_stop(void) {
    stop_capture();
}

void furi_hal_rfid_set_read_period(uint32_t period) {
    UNUSED(period);
}

void furi_hal_rfid_set_read_pulse(uint32_t pulse) {
    UNUSED(pulse);
}

void furi_hal_rfid_field_detect_start(void) {
}

void furi_hal_rfid_field_detect_stop(void) {
}

bool furi_hal_rfid_field_is_present(uint32_t* frequency) {
    if(frequency) {
        *frequency = 0;
    }
    return false;
}

/* ---- Fox One additions ---- */

bool furi_hal_rfid_read_start(void) {
    furi_hal_rfid_read_stop();
    field_on();
    reading = true;
    return true;
}

size_t furi_hal_rfid_read(int32_t* timings, size_t max, uint32_t timeout_ms) {
    furi_delay_ms(timeout_ms < 10 ? timeout_ms : 10);
    if(!reading || !tag_in_field()) {
        return 0;
    }
    const size_t count = max < 30 ? max : 30;
    for(size_t i = 0; i < count; i++) {
        timings[i] = frame[frame_position];
        frame_position = (frame_position + 1) % frame_size;
    }
    return count;
}

void furi_hal_rfid_read_stop(void) {
    stop_capture();
    reading = false;
    field_is_on = false;
}

bool furi_hal_rfid_modulate(const int32_t* timings, size_t count) {
    if(!field_is_on || !timings || count == 0) {
        return false;
    }
    tag_init();
    T5577Command commands[16];
    const size_t found = t5577_decode_sequence(timings, count, commands, COUNT_OF(commands));
    for(size_t i = 0; i < found; i++) {
        const T5577Command* command = &commands[i];
        if(command->opcode == T5577_OPCODE_PAGE_0 && (command->bit_count == 36 || command->bit_count == 68)) {
            /* A tag without password mode ignores the password bits. */
            tag_blocks[command->block] = command->data;
            FURI_LOG_I(TAG, "T5577 block %u = %08lX", command->block, (unsigned long)command->data);
        } else if(command->opcode == T5577_OPCODE_PAGE_1 && command->bit_count >= 36) {
            FURI_LOG_I(TAG, "T5577 page 1 block %u = %08lX", command->block, (unsigned long)command->data);
        }
    }
    tag_frame();
    return true;
}
