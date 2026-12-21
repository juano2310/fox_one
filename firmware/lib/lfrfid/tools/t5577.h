#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* T5577 writable 125 kHz tag: Flipper's lib/lfrfid/tools/t5577.h (the
 * LFRFIDT5577 request and block 0 bits), plus the field sequence a write is
 * made of, so it can be built and checked without hardware.
 *
 * A reader writes a T5577 by switching its field off for short gaps: a start
 * gap, then each bit as field-on time (short = 0, long = 1) followed by a
 * write gap. Times are in field clocks (Tc, 8 us at 125 kHz). */

#define LFRFID_T5577_BLOCK_COUNT 8
#define T5577_BLOCKS_IN_PAGE_0 8
#define T5577_BLOCKS_IN_PAGE_1 4

/* Block 0 (configuration) bits */
#define LFRFID_T5577_POR_DELAY 0x00000001
#define LFRFID_T5577_ST_TERMINATOR 0x00000008
#define LFRFID_T5577_PWD 0x00000010
#define LFRFID_T5577_MAXBLOCK_SHIFT 5
#define LFRFID_T5577_AOR 0x00000200
#define LFRFID_T5577_PSKCF_RF_2 0
#define LFRFID_T5577_PSKCF_RF_4 0x00000400
#define LFRFID_T5577_PSKCF_RF_8 0x00000800
#define LFRFID_T5577_MODULATION_DIRECT 0
#define LFRFID_T5577_MODULATION_PSK1 0x00001000
#define LFRFID_T5577_MODULATION_PSK2 0x00002000
#define LFRFID_T5577_MODULATION_PSK3 0x00003000
#define LFRFID_T5577_MODULATION_FSK1 0x00004000
#define LFRFID_T5577_MODULATION_FSK2 0x00005000
#define LFRFID_T5577_MODULATION_FSK1a 0x00006000
#define LFRFID_T5577_MODULATION_FSK2a 0x00007000
#define LFRFID_T5577_MODULATION_MANCHESTER 0x00008000
#define LFRFID_T5577_MODULATION_BIPHASE 0x00010000
#define LFRFID_T5577_MODULATION_DIPHASE 0x00018000
#define LFRFID_T5577_X_MODE 0x00020000
#define LFRFID_T5577_BITRATE_RF_8 0
#define LFRFID_T5577_BITRATE_RF_16 0x00040000
#define LFRFID_T5577_BITRATE_RF_32 0x00080000
#define LFRFID_T5577_BITRATE_RF_40 0x000C0000
#define LFRFID_T5577_BITRATE_RF_50 0x00100000
#define LFRFID_T5577_BITRATE_RF_64 0x00140000
#define LFRFID_T5577_BITRATE_RF_100 0x00180000
#define LFRFID_T5577_BITRATE_RF_128 0x001C0000
#define LFRFID_T5577_TESTMODE_DISABLED 0x60000000

typedef struct {
    uint32_t block[LFRFID_T5577_BLOCK_COUNT];
    uint32_t blocks_to_write;
    uint8_t mask;
} LFRFIDT5577;

/* Flipper's API. They need the reader (furi_hal_rfid_modulate) and are
 * compiled with the applications (applications/drivers/lfrfid/t5577_write.c). */

/** Write blocks 0 .. blocks_to_write-1 of page 0, without a password. */
void t5577_write(LFRFIDT5577* data);
/** The same, to a tag protected by `password`. */
void t5577_write_with_pass(LFRFIDT5577* data, uint32_t password);
/** Write the blocks of `page` whose bit is set in data->mask (bit 0 = block 0). */
void t5577_write_with_mask(LFRFIDT5577* data, uint8_t page, bool with_pass, uint32_t password);

/*
 * Fox One: the field sequence. Timings are signed microseconds:
 * positive = field on, negative = field off (a gap). Flipper's timings.
 */
#define T5577_TC_US 8
#define T5577_TIMING_WAIT_TIME 400 /* field on before a command, and after programming */
#define T5577_TIMING_START_GAP 30
#define T5577_TIMING_WRITE_GAP 18
#define T5577_TIMING_DATA_0 24
#define T5577_TIMING_DATA_1 56
#define T5577_TIMING_PROGRAM 700

#define T5577_OPCODE_PAGE_0 0x2
#define T5577_OPCODE_PAGE_1 0x3
#define T5577_OPCODE_RESET 0x0

/** Enough timings for one block write with a password, and the reset after it. */
#define T5577_SEQUENCE_PER_BLOCK 160

typedef struct {
    int32_t* timings;
    size_t max;
    size_t count;
    bool overflow;
} T5577Sequence;

void t5577_sequence_init(T5577Sequence* sequence, int32_t* timings, size_t max);
/** Field on (positive) or off (negative) for `us`, merged with the previous timing of the same sign. */
void t5577_sequence_add(T5577Sequence* sequence, int32_t us);
/** One block: wait, start gap, opcode, [password], lock bit, data, address, programming time, then a reset. */
void t5577_sequence_write_block(
    T5577Sequence* sequence,
    uint8_t page,
    uint8_t block,
    bool lock_bit,
    uint32_t data,
    bool with_pass,
    uint32_t password);
/** Flipper's closing reset command: start gap, then the bits 1, 0. */
void t5577_sequence_reset(T5577Sequence* sequence);

/**
 * The whole sequence for one of Flipper's three write calls: with use_mask,
 * the blocks of `page` selected by data->mask (t5577_write_with_mask);
 * otherwise blocks 0 .. blocks_to_write-1 of page 0. Returns the count, 0 if
 * `max` was too small.
 */
size_t t5577_encode_write(
    const LFRFIDT5577* data,
    uint8_t page,
    bool use_mask,
    bool with_pass,
    uint32_t password,
    int32_t* timings,
    size_t max);

/** One command recovered from a field sequence (the inverse, for tests and the simulated tag). */
typedef struct {
    uint8_t opcode;
    uint8_t bit_count; /* after the opcode */
    bool with_pass;
    uint32_t password;
    bool lock_bit;
    uint32_t data;
    uint8_t block;
} T5577Command;

/**
 * Split a field sequence into commands, classifying the field-on times
 * between gaps as 0 or 1 bits (with a 25% margin). Commands that are not
 * block writes come back with bit_count set and the rest zero.
 * Returns the number of commands, at most `max`.
 */
size_t t5577_decode_sequence(const int32_t* timings, size_t count, T5577Command* commands, size_t max);

#ifdef __cplusplus
}
#endif
