#include <furi.h>
#include <furi_hal_rfid.h>

#include <stdlib.h>

#include <lfrfid/tools/t5577.h>

/* Flipper's t5577_write* on the EM4095: the field comes on, the whole write
 * (every block, then Flipper's closing reset) is built as one field sequence
 * by lib/lfrfid/tools/t5577.c and played on MOD by the RMT, then the front
 * end is switched off again, as Flipper's t5577_start/t5577_stop do. */

#define TAG "T5577"

static void t5577_run(const LFRFIDT5577* data, uint8_t page, bool use_mask, bool with_pass, uint32_t password) {
    furi_check(data);
    size_t blocks = 0;
    if(use_mask) {
        for(unsigned i = 0; i < 8; i++) {
            blocks += (data->mask >> i) & 1u;
        }
    } else {
        blocks = data->blocks_to_write;
    }
    const size_t max = (blocks + 1) * T5577_SEQUENCE_PER_BLOCK;
    int32_t* timings = malloc(max * sizeof(int32_t));
    furi_check(timings);
    const size_t count = t5577_encode_write(data, page, use_mask, with_pass, password, timings, max);
    if(count == 0) {
        FURI_LOG_E(TAG, "Sequence too long");
    } else {
        furi_hal_rfid_tim_read_start(125000, 0.5f);
        if(!furi_hal_rfid_modulate(timings, count)) {
            FURI_LOG_E(TAG, "Field modulation failed");
        }
        furi_hal_rfid_tim_read_stop();
        furi_hal_rfid_pins_reset();
    }
    free(timings);
}

void t5577_write(LFRFIDT5577* data) {
    t5577_run(data, 0, false, false, 0);
}

void t5577_write_with_pass(LFRFIDT5577* data, uint32_t password) {
    t5577_run(data, 0, false, true, password);
}

void t5577_write_with_mask(LFRFIDT5577* data, uint8_t page, bool with_pass, uint32_t password) {
    t5577_run(data, page, true, with_pass, password);
}
