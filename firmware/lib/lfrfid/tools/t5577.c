#include "t5577.h"

void t5577_sequence_init(T5577Sequence* sequence, int32_t* timings, size_t max) {
    sequence->timings = timings;
    sequence->max = max;
    sequence->count = 0;
    sequence->overflow = false;
}

void t5577_sequence_add(T5577Sequence* sequence, int32_t us) {
    if(us == 0) {
        return;
    }
    if(sequence->count > 0 && (sequence->timings[sequence->count - 1] > 0) == (us > 0)) {
        sequence->timings[sequence->count - 1] += us;
        return;
    }
    if(sequence->count >= sequence->max) {
        sequence->overflow = true;
        return;
    }
    sequence->timings[sequence->count++] = us;
}

static void field_on(T5577Sequence* sequence, uint32_t tc) {
    t5577_sequence_add(sequence, (int32_t)(tc * T5577_TC_US));
}

static void gap(T5577Sequence* sequence, uint32_t tc) {
    t5577_sequence_add(sequence, -(int32_t)(tc * T5577_TC_US));
}

static void write_bit(T5577Sequence* sequence, bool value) {
    field_on(sequence, value ? T5577_TIMING_DATA_1 : T5577_TIMING_DATA_0);
    gap(sequence, T5577_TIMING_WRITE_GAP);
}

static void write_bits(T5577Sequence* sequence, uint32_t value, unsigned count) {
    for(unsigned i = 0; i < count; i++) {
        write_bit(sequence, (value >> (count - 1 - i)) & 1);
    }
}

void t5577_sequence_reset(T5577Sequence* sequence) {
    gap(sequence, T5577_TIMING_START_GAP);
    write_bit(sequence, true);
    write_bit(sequence, false);
}

void t5577_sequence_write_block(
    T5577Sequence* sequence,
    uint8_t page,
    uint8_t block,
    bool lock_bit,
    uint32_t data,
    bool with_pass,
    uint32_t password) {
    field_on(sequence, T5577_TIMING_WAIT_TIME);
    gap(sequence, T5577_TIMING_START_GAP);
    write_bits(sequence, page == 1 ? T5577_OPCODE_PAGE_1 : T5577_OPCODE_PAGE_0, 2);
    if(with_pass) {
        write_bits(sequence, password, 32);
    }
    write_bit(sequence, lock_bit);
    write_bits(sequence, data, 32);
    write_bits(sequence, block, 3);
    field_on(sequence, T5577_TIMING_PROGRAM + T5577_TIMING_WAIT_TIME);
    t5577_sequence_reset(sequence);
}

size_t t5577_encode_write(
    const LFRFIDT5577* data,
    uint8_t page,
    bool use_mask,
    bool with_pass,
    uint32_t password,
    int32_t* timings,
    size_t max) {
    T5577Sequence sequence;
    t5577_sequence_init(&sequence, timings, max);
    if(use_mask) {
        const size_t blocks = page == 0 ? T5577_BLOCKS_IN_PAGE_0 : T5577_BLOCKS_IN_PAGE_1;
        for(size_t i = 0; i < blocks; i++) {
            if(data->mask & (1u << i)) {
                t5577_sequence_write_block(&sequence, page, (uint8_t)i, false, data->block[i], with_pass, password);
            }
        }
    } else {
        for(size_t i = 0; i < data->blocks_to_write && i < LFRFID_T5577_BLOCK_COUNT; i++) {
            t5577_sequence_write_block(&sequence, 0, (uint8_t)i, false, data->block[i], with_pass, password);
        }
    }
    t5577_sequence_reset(&sequence);
    /* End with the field on, so the last gap is a gap. */
    field_on(&sequence, T5577_TIMING_WAIT_TIME);
    return sequence.overflow ? 0 : sequence.count;
}

static int classify(int32_t on_us) {
    const int32_t zero = T5577_TIMING_DATA_0 * T5577_TC_US;
    const int32_t one = T5577_TIMING_DATA_1 * T5577_TC_US;
    if(on_us >= zero * 3 / 4 && on_us <= zero * 5 / 4) return 0;
    if(on_us >= one * 3 / 4 && on_us <= one * 5 / 4) return 1;
    return -1;
}

static void finish(const uint8_t* bits, unsigned count, T5577Command* command) {
    command->bit_count = (uint8_t)(count >= 2 ? count - 2 : 0);
    command->opcode = count >= 2 ? (uint8_t)(bits[0] << 1 | bits[1]) : 0;
    unsigned position = 2;
    uint32_t value = 0;
    if(count == 2 + 1 + 32 + 3 || count == 2 + 32 + 1 + 32 + 3) {
        command->with_pass = count > 2 + 1 + 32 + 3;
        if(command->with_pass) {
            for(unsigned i = 0; i < 32; i++) value = value << 1 | bits[position++];
            command->password = value;
        }
        command->lock_bit = bits[position++];
        value = 0;
        for(unsigned i = 0; i < 32; i++) value = value << 1 | bits[position++];
        command->data = value;
        command->block = (uint8_t)(bits[position] << 2 | bits[position + 1] << 1 | bits[position + 2]);
    }
}

size_t t5577_decode_sequence(const int32_t* timings, size_t count, T5577Command* commands, size_t max) {
    const int32_t start_gap_min = T5577_TIMING_START_GAP * T5577_TC_US * 3 / 4;
    size_t found = 0;
    uint8_t bits[2 + 32 + 1 + 32 + 3 + 1];
    unsigned bit_count = 0;
    bool in_command = false;
    for(size_t i = 0; i < count && found < max; i++) {
        const int32_t t = timings[i];
        if(t < 0) {
            if(-t >= start_gap_min && !in_command) {
                in_command = true;
                bit_count = 0;
            }
            continue; /* write gaps separate bits */
        }
        if(!in_command) {
            continue;
        }
        const int bit = classify(t);
        if(bit >= 0 && bit_count < sizeof(bits)) {
            bits[bit_count++] = (uint8_t)bit;
            /* A bit followed by no gap (or the end) closes the command. */
            if(i + 1 < count) {
                continue;
            }
        }
        /* A long field-on time (programming, waiting) ends the command. Its
         * last bit was counted before it if it was a bit. */
        T5577Command* command = &commands[found++];
        *command = (T5577Command){0};
        finish(bits, bit_count, command);
        in_command = false;
        bit_count = 0;
    }
    return found;
}
