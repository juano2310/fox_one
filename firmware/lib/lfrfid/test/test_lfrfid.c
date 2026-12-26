/* Host tests for 125 kHz RFID: T5577 write sequences and their decoding,
 * EM4100 to T5577 configuration, EM4100 at RF/16, /32 and /64, ProtocolDict
 * and the .rfid file. Built and run by `make -C targets/host unit`. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <lfrfid/em4100.h>
#include <lfrfid/lfrfid_dict_file.h>
#include <lfrfid/tools/t5577.h>
#include <toolbox/protocols/protocol_dict.h>

static int failures = 0;
static int checks = 0;

#define CHECK(condition)                                                \
    do {                                                                \
        checks++;                                                       \
        if(!(condition)) {                                              \
            failures++;                                                 \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #condition); \
        }                                                               \
    } while(0)

#define TC(x) ((x) * T5577_TC_US)

static const uint8_t tag[EM4100_DATA_SIZE] = {0x01, 0x23, 0x45, 0x67, 0x89};

static int32_t sum(const int32_t* timings, size_t count, bool field_on) {
    int32_t total = 0;
    for(size_t i = 0; i < count; i++) {
        if((timings[i] > 0) == field_on) total += timings[i] > 0 ? timings[i] : -timings[i];
    }
    return total;
}

static void test_t5577_block_sequence(void) {
    int32_t timings[T5577_SEQUENCE_PER_BLOCK];
    T5577Sequence sequence;
    t5577_sequence_init(&sequence, timings, T5577_SEQUENCE_PER_BLOCK);
    t5577_sequence_write_block(&sequence, 0, 5, false, 0x80000001u, false, 0);
    CHECK(!sequence.overflow);
    /* wait, start gap, then opcode 1 0 */
    CHECK(timings[0] == TC(T5577_TIMING_WAIT_TIME));
    CHECK(timings[1] == -TC(T5577_TIMING_START_GAP));
    CHECK(timings[2] == TC(T5577_TIMING_DATA_1));
    CHECK(timings[3] == -TC(T5577_TIMING_WRITE_GAP));
    CHECK(timings[4] == TC(T5577_TIMING_DATA_0));
    CHECK(timings[6] == TC(T5577_TIMING_DATA_0)); /* lock bit 0 */
    CHECK(timings[8] == TC(T5577_TIMING_DATA_1)); /* data bit 31 */
    /* 2 + 1 + 32 + 3 bits, each a field-on time and a write gap, and the
     * programming time; then the reset (start gap merged with nothing: the
     * programming time is field on). */
    const size_t bits = 2 + 1 + 32 + 3;
    CHECK(sequence.count == 2 + bits * 2 + 1 + 1 + 4);
    CHECK(timings[2 + bits * 2] == TC(T5577_TIMING_PROGRAM + T5577_TIMING_WAIT_TIME));
    CHECK(timings[2 + bits * 2 + 1] == -TC(T5577_TIMING_START_GAP));
    /* Bits 1 (opcode), 1 (data 31), 1 (data 0), 1 0 1 (block 5), reset 1:
     * six 1s; the other bits are 0s. */
    const int32_t ones = 6, zeros = (int32_t)bits - 5 + 1;
    CHECK(sum(timings, sequence.count, true) ==
          TC(T5577_TIMING_WAIT_TIME + T5577_TIMING_PROGRAM + T5577_TIMING_WAIT_TIME) + ones * TC(T5577_TIMING_DATA_1) +
              zeros * TC(T5577_TIMING_DATA_0));
    CHECK(sum(timings, sequence.count, false) ==
          2 * TC(T5577_TIMING_START_GAP) + (int32_t)(bits + 2) * TC(T5577_TIMING_WRITE_GAP));
}

/* The block writes of a sequence; each is followed by a reset command (and
 * the closing reset merges into the last one: their gaps join). */
static size_t decode_writes(const int32_t* timings, size_t count, T5577Command* writes, size_t max, size_t* resets) {
    T5577Command commands[32];
    const size_t found = t5577_decode_sequence(timings, count, commands, 32);
    size_t write_count = 0;
    *resets = 0;
    for(size_t i = 0; i < found; i++) {
        if(commands[i].bit_count >= 36 && write_count < max) {
            writes[write_count++] = commands[i];
        } else if(commands[i].opcode == 2 && (commands[i].bit_count == 0 || commands[i].bit_count == 2)) {
            (*resets)++;
        }
    }
    return write_count;
}

static void test_t5577_write_and_decode(void) {
    LFRFIDT5577 request = {0};
    em4100_to_t5577(tag, 64, &request);
    CHECK(request.blocks_to_write == 3);
    CHECK(request.block[0] == 0x00148040u); /* Manchester, RF/64, max block 2 */
    CHECK(request.block[1] == (uint32_t)(em4100_encode(tag) >> 32));
    CHECK(request.block[2] == (uint32_t)em4100_encode(tag));

    const size_t max = 4 * T5577_SEQUENCE_PER_BLOCK;
    int32_t* timings = malloc(max * sizeof(int32_t));
    const size_t count = t5577_encode_write(&request, 0, false, false, 0, timings, max);
    CHECK(count > 0);
    CHECK(timings[count - 1] > 0); /* ends with the field on */
    CHECK(t5577_encode_write(&request, 0, false, false, 0, timings, 100) == 0); /* too small */

    T5577Command commands[8];
    size_t resets = 0;
    size_t found = decode_writes(timings, count, commands, 8, &resets);
    CHECK(found == 3);
    CHECK(resets == 3);
    for(size_t i = 0; i < 3 && i < found; i++) {
        CHECK(commands[i].opcode == T5577_OPCODE_PAGE_0);
        CHECK(commands[i].bit_count == 36);
        CHECK(!commands[i].with_pass);
        CHECK(commands[i].block == i);
        CHECK(commands[i].data == request.block[i]);
        CHECK(!commands[i].lock_bit);
    }

    /* The blocks read back are the tag. */
    uint8_t data[EM4100_DATA_SIZE] = {0};
    CHECK(em4100_decode_frame((uint64_t)commands[1].data << 32 | commands[2].data, data));
    CHECK(memcmp(data, tag, sizeof(tag)) == 0);

    /* With a password */
    const size_t count_pass = t5577_encode_write(&request, 0, false, true, 0x51243648u, timings, max);
    found = decode_writes(timings, count_pass, commands, 8, &resets);
    CHECK(found == 3);
    CHECK(commands[0].with_pass && commands[0].password == 0x51243648u && commands[0].bit_count == 68);
    CHECK(commands[2].data == request.block[2] && commands[2].block == 2);

    /* With a mask, page 1 */
    LFRFIDT5577 masked = {.mask = 0x06};
    masked.block[1] = 0xDEADBEEFu;
    masked.block[2] = 0x12345678u;
    masked.block[3] = 0xFFFFFFFFu; /* not selected */
    const size_t count_mask = t5577_encode_write(&masked, 1, true, false, 0, timings, max);
    found = decode_writes(timings, count_mask, commands, 8, &resets);
    CHECK(found == 2);
    CHECK(resets == 2);
    CHECK(commands[0].opcode == T5577_OPCODE_PAGE_1 && commands[0].block == 1 && commands[0].data == 0xDEADBEEFu);
    CHECK(commands[1].opcode == T5577_OPCODE_PAGE_1 && commands[1].block == 2 && commands[1].data == 0x12345678u);
    free(timings);
}

static void test_em4100_rates(void) {
    LFRFIDT5577 request;
    em4100_to_t5577(tag, 32, &request);
    CHECK(request.block[0] == (LFRFID_T5577_MODULATION_MANCHESTER | LFRFID_T5577_BITRATE_RF_32 | 0x40u));
    em4100_to_t5577(tag, 16, &request);
    CHECK(request.block[0] == (LFRFID_T5577_MODULATION_MANCHESTER | LFRFID_T5577_BITRATE_RF_16 | 0x40u));

    const uint8_t clocks[] = {64, 32, 16};
    for(size_t c = 0; c < 3; c++) {
        int32_t timings[260];
        const size_t count = em4100_encode_timings_clocked(tag, clocks[c], timings, 260);
        CHECK(count > 0);
        for(size_t d = 0; d < 3; d++) {
            Em4100Decoder decoder;
            em4100_decoder_reset(&decoder);
            uint8_t data[EM4100_DATA_SIZE] = {0};
            bool decoded = false;
            /* two frames */
            for(size_t i = 0; i < count * 2 && !decoded; i++) {
                const int32_t t = timings[i % count];
                decoded = em4100_decoder_feed_clocked(&decoder, clocks[d], t > 0, (uint32_t)(t > 0 ? t : -t), data);
            }
            CHECK(decoded == (c == d));
            if(c == d) CHECK(memcmp(data, tag, sizeof(tag)) == 0);
        }
    }
}

/* ---- ProtocolDict with two small protocols ---- */

typedef struct {
    uint8_t data[8];
    int fed;
} TestProtocol;

static void* test_alloc(void) {
    return calloc(1, sizeof(TestProtocol));
}
static void test_free(void* p) {
    free(p);
}
static uint8_t* test_get_data(void* p) {
    return ((TestProtocol*)p)->data;
}
static void test_start(void* p) {
    ((TestProtocol*)p)->fed = 0;
}
/* Ready after three levels. */
static bool test_feed(void* p, bool level, uint32_t duration) {
    TestProtocol* protocol = p;
    protocol->data[0] = (uint8_t)duration;
    return ++protocol->fed == 3;
}

static const ProtocolBase test_em4100 = {
    .name = "EM4100",
    .manufacturer = "EM-Micro",
    .data_size = 5,
    .features = 1,
    .validate_count = 3,
    .alloc = test_alloc,
    .free = test_free,
    .get_data = test_get_data,
    .decoder = {.start = test_start, .feed = test_feed},
};
static const ProtocolBase test_h10301 = {
    .name = "H10301",
    .manufacturer = "HID",
    .data_size = 3,
    .features = 2,
    .alloc = test_alloc,
    .free = test_free,
    .get_data = test_get_data,
};
static const ProtocolBase* const test_protocols[] = {&test_em4100, &test_h10301};

static bool file_contains(const char* path, const char* text) {
    FILE* file = fopen(path, "r");
    if(!file) return false;
    char buffer[512];
    const size_t size = fread(buffer, 1, sizeof(buffer) - 1, file);
    fclose(file);
    buffer[size] = 0;
    return strstr(buffer, text) != NULL;
}

static void write_file(const char* path, const char* text) {
    FILE* file = fopen(path, "w");
    if(file) {
        fputs(text, file);
        fclose(file);
    }
}

static void test_protocol_dict_and_file(void) {
    ProtocolDict* dict = protocol_dict_alloc(test_protocols, 2);
    CHECK(protocol_dict_get_max_data_size(dict) == 5);
    CHECK(protocol_dict_get_protocol_by_name(dict, "H10301") == 1);
    CHECK(protocol_dict_get_protocol_by_name(dict, "Nope") == PROTOCOL_NO);
    CHECK(strcmp(protocol_dict_get_manufacturer(dict, 0), "EM-Micro") == 0);
    CHECK(protocol_dict_get_validate_count(dict, 0) == 3);

    protocol_dict_decoders_start(dict);
    CHECK(protocol_dict_decoders_feed_by_feature(dict, 2, true, 10) == PROTOCOL_NO); /* only H10301, no decoder */
    CHECK(protocol_dict_decoders_feed(dict, true, 11) == PROTOCOL_NO);
    CHECK(protocol_dict_decoders_feed(dict, false, 12) == PROTOCOL_NO);
    CHECK(protocol_dict_decoders_feed(dict, true, 13) == 0);
    CHECK(protocol_dict_encoder_start(dict, 0) == false);
    CHECK(level_duration_is_reset(protocol_dict_encoder_yield(dict, 0)));

    protocol_dict_set_data(dict, 0, tag, sizeof(tag));
    CHECK(lfrfid_dict_file_save(dict, 0, "test_lfrfid.rfid"));
    CHECK(file_contains("test_lfrfid.rfid", "Filetype: Flipper RFID key\nVersion: 1\n"));
    CHECK(file_contains("test_lfrfid.rfid", "Key type: EM4100\n"));
    CHECK(file_contains("test_lfrfid.rfid", "Data: 01 23 45 67 89\n"));

    const uint8_t zero[5] = {0};
    protocol_dict_set_data(dict, 0, zero, sizeof(zero));
    CHECK(lfrfid_dict_file_load(dict, "test_lfrfid.rfid") == 0);
    uint8_t data[5] = {0};
    protocol_dict_get_data(dict, 0, data, sizeof(data));
    CHECK(memcmp(data, tag, sizeof(tag)) == 0);

    /* A file written by a Flipper */
    write_file(
        "test_lfrfid_h10301.rfid",
        "Filetype: Flipper RFID key\nVersion: 1\n# Key type can be EM4100, H10301, ...\nKey type: H10301\nData: 1D 7A 9C\n");
    CHECK(lfrfid_dict_file_load(dict, "test_lfrfid_h10301.rfid") == 1);
    protocol_dict_get_data(dict, 1, data, 3);
    CHECK(data[0] == 0x1D && data[1] == 0x7A && data[2] == 0x9C);

    write_file("test_lfrfid_bad.rfid", "Filetype: Flipper RFID key\nVersion: 1\nKey type: Indala26\nData: 01 02 03 04\n");
    CHECK(lfrfid_dict_file_load(dict, "test_lfrfid_bad.rfid") == PROTOCOL_NO); /* not in this dict */
    write_file("test_lfrfid_bad.rfid", "Filetype: Flipper NFC device\nVersion: 1\nKey type: H10301\nData: 01 02 03\n");
    CHECK(lfrfid_dict_file_load(dict, "test_lfrfid_bad.rfid") == PROTOCOL_NO);
    write_file("test_lfrfid_bad.rfid", "Filetype: Flipper RFID key\nVersion: 1\nKey type: H10301\nData: 01 02\n");
    CHECK(lfrfid_dict_file_load(dict, "test_lfrfid_bad.rfid") == PROTOCOL_NO); /* short data */
    CHECK(lfrfid_dict_file_load(dict, "no_such_file.rfid") == PROTOCOL_NO);
    CHECK(!lfrfid_dict_file_save(dict, PROTOCOL_NO, "test_lfrfid.rfid"));

    remove("test_lfrfid.rfid");
    remove("test_lfrfid_h10301.rfid");
    remove("test_lfrfid_bad.rfid");
    protocol_dict_free(dict);
}

int main(void) {
    test_t5577_block_sequence();
    test_t5577_write_and_decode();
    test_em4100_rates();
    test_protocol_dict_and_file();
    printf("lfrfid: %d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
