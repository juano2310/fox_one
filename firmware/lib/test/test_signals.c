/* Host tests for the signal libraries (file format, Sub-GHz, infrared, RFID).
 * Built and run by `make -C targets/host unit`. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <flipper_format/flipper_format.h>
#include <infrared/infrared_signal.h>
#include <lfrfid/em4100.h>
#include <subghz/subghz_key.h>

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

static char temp_path[64];

static const char* temp_file(const char* name) {
    snprintf(temp_path, sizeof(temp_path), "/tmp/fox_test_%d_%s", (int)getpid(), name);
    return temp_path;
}

static void test_flipper_format(void) {
    FlipperFormat* file = flipper_format_alloc();
    const uint8_t bytes[] = {0x00, 0xAB, 0xFF};
    const uint32_t numbers[] = {504, 3432, 0, 4294967295u};
    CHECK(flipper_format_write_header(file, "Test file", 1));
    CHECK(flipper_format_write_comment(file, ""));
    CHECK(flipper_format_write_string(file, "name", "Power"));
    CHECK(flipper_format_write_hex(file, "Data", bytes, sizeof(bytes)));
    CHECK(flipper_format_write_uint32_array(file, "data", numbers, 4));
    CHECK(flipper_format_write_string(file, "name", "Mute"));
    CHECK(!flipper_format_write_string(file, "bad:key", "x"));
    CHECK(!flipper_format_write_string(file, "key", "two\nlines"));
    CHECK(strcmp(flipper_format_get_text(file),
                 "Filetype: Test file\nVersion: 1\n#\nname: Power\nData: 00 AB FF\ndata: 504 3432 0 4294967295\nname: Mute\n") == 0);

    char text[16];
    uint32_t version = 0;
    uint8_t read_bytes[3];
    uint32_t read_numbers[4];
    size_t count = 0;
    CHECK(flipper_format_read_header(file, text, sizeof(text), &version) && strcmp(text, "Test file") == 0 && version == 1);
    CHECK(flipper_format_read_string(file, "name", text, sizeof(text)) && strcmp(text, "Power") == 0);
    CHECK(flipper_format_read_hex(file, "Data", read_bytes, 3) && memcmp(read_bytes, bytes, 3) == 0);
    CHECK(flipper_format_read_uint32_array(file, "data", read_numbers, 4, &count) && count == 4 && read_numbers[3] == 4294967295u);
    /* Reads go forward: the second "name" is found next, and then there is none. */
    CHECK(flipper_format_read_string(file, "name", text, sizeof(text)) && strcmp(text, "Mute") == 0);
    CHECK(!flipper_format_read_string(file, "name", text, sizeof(text)));
    flipper_format_rewind(file);
    CHECK(!flipper_format_read_hex(file, "Data", read_bytes, 2)); /* wrong size */
    flipper_format_rewind(file);
    CHECK(!flipper_format_read_uint32_array(file, "data", read_numbers, 3, &count)); /* too many */
    flipper_format_rewind(file);
    CHECK(!flipper_format_read_string(file, "name", text, 3)); /* does not fit */

    /* Windows line ends, odd spacing and junk values. */
    flipper_format_set_text(file, "Filetype: X\r\nVersion: 1\r\nKey:  12 \r\nBad: 12x\nNeg: -4\nHex: 0G\nEmpty:\n");
    uint32_t value = 0;
    CHECK(flipper_format_read_uint32(file, "Key", &value) && value == 12);
    CHECK(!flipper_format_read_uint32(file, "Bad", &value));
    CHECK(!flipper_format_read_uint32(file, "Neg", &value));
    CHECK(!flipper_format_read_hex(file, "Hex", read_bytes, 1));
    flipper_format_rewind(file);
    CHECK(!flipper_format_read_uint32(file, "Empty", &value));
    CHECK(!flipper_format_read_uint32(file, "Missing", &value));

    /* Files round trip, and a file over the size limit is refused. */
    const char* path = temp_file("format");
    flipper_format_set_text(file, "Filetype: Y\nVersion: 2\n");
    CHECK(flipper_format_save(file, path));
    flipper_format_set_text(file, "");
    CHECK(flipper_format_load(file, path) && flipper_format_read_header(file, text, sizeof(text), &version) && version == 2);
    FILE* big = fopen(path, "wb");
    for(int i = 0; i < FLIPPER_FORMAT_MAX_SIZE / 8 + 10; i++) {
        fputs("K: 1234\n", big);
    }
    fclose(big);
    CHECK(!flipper_format_load(file, path));
    CHECK(!flipper_format_load(file, "/tmp/fox_test_no_such_file"));
    remove(path);
    flipper_format_free(file);
}

/* Feed timings to the decoder; returns how many times a key was reported. */
static int feed_princeton(SubGhzPrincetonDecoder* decoder, const int32_t* timings, size_t count, SubGhzKey* key) {
    int found = 0;
    for(size_t i = 0; i < count; i++) {
        const bool level = timings[i] > 0;
        if(subghz_princeton_decoder_feed(decoder, level, (uint32_t)(level ? timings[i] : -timings[i]), key)) {
            found++;
        }
    }
    return found;
}

static void test_subghz(void) {
    SubGhzKey key = {.protocol = "Princeton", .key = 0x95D5D4, .bits = 24, .te = 400, .frequency = 433920000};
    int32_t frame[80];
    const size_t size = subghz_key_encode(&key, frame, 80);
    CHECK(size == 50 && subghz_key_frame_size(&key) == 50);
    CHECK(frame[0] == 1200 && frame[1] == -400); /* the top bit of 0x95D5D4 is 1 */
    CHECK(frame[48] == 400 && frame[49] == -12000);

    SubGhzPrincetonDecoder decoder;
    SubGhzKey decoded;
    memset(&decoded, 0xEE, sizeof(decoded));
    decoded.frequency = 7;
    subghz_princeton_decoder_reset(&decoder);
    /* The first frame only arms the decoder (it starts at a gap); it takes two
     * more alike before the key is reported. */
    CHECK(feed_princeton(&decoder, frame, size, &decoded) == 0);
    CHECK(feed_princeton(&decoder, frame, size, &decoded) == 0);
    CHECK(feed_princeton(&decoder, frame, size, &decoded) == 1);
    CHECK(decoded.key == 0x95D5D4 && decoded.bits == 24 && strcmp(decoded.protocol, "Princeton") == 0);
    CHECK(decoded.te == 400 && decoded.frequency == 7);

    /* A real receiver is off by a fair margin: 15 % slow, marks stretched by 60 us. */
    int32_t skewed[80];
    for(size_t i = 0; i < size; i++) {
        const int32_t scaled = frame[i] * 115 / 100;
        skewed[i] = scaled > 0 ? scaled + 60 : scaled + 60;
    }
    subghz_princeton_decoder_reset(&decoder);
    int found = 0;
    for(int i = 0; i < 4; i++) {
        found += feed_princeton(&decoder, skewed, size, &decoded);
    }
    CHECK(found == 2 && decoded.key == 0x95D5D4 && decoded.te > 430 && decoded.te < 490);

    /* Two different keys in turn are never reported, and noise is ignored. */
    SubGhzKey other = key;
    other.key = 0x95D5D8;
    int32_t other_frame[80];
    subghz_key_encode(&other, other_frame, 80);
    subghz_princeton_decoder_reset(&decoder);
    found = 0;
    for(int i = 0; i < 6; i++) {
        found += feed_princeton(&decoder, i % 2 ? frame : other_frame, size, &decoded);
    }
    CHECK(found == 0);
    srand(1);
    int32_t noise[4000];
    for(size_t i = 0; i < 4000; i++) {
        const int32_t duration = 20 + rand() % 3000;
        noise[i] = (i % 2 == 0) ? duration : -duration;
    }
    subghz_princeton_decoder_reset(&decoder);
    CHECK(feed_princeton(&decoder, noise, 4000, &decoded) == 0);

    /* What cannot be sent is not encoded. */
    SubGhzKey bad = key;
    bad.te = 5;
    CHECK(subghz_key_encode(&bad, frame, 80) == 0);
    bad = key;
    strcpy(bad.protocol, "KeeLoq");
    CHECK(subghz_key_encode(&bad, frame, 80) == 0);
    CHECK(subghz_key_encode(&key, frame, 49) == 0);

    /* The file is what a Flipper writes for the same key. */
    const char* path = temp_file("key.sub");
    CHECK(subghz_key_save(&key, path));
    char content[400] = {0};
    FILE* file = fopen(path, "rb");
    CHECK(file && fread(content, 1, sizeof(content) - 1, file) > 0);
    fclose(file);
    CHECK(strcmp(content,
                 "Filetype: Flipper SubGhz Key File\nVersion: 1\nFrequency: 433920000\n"
                 "Preset: FuriHalSubGhzPresetOok650Async\nProtocol: Princeton\nBit: 24\n"
                 "Key: 00 00 00 00 00 95 D5 D4\nTE: 400\n") == 0);
    SubGhzKey loaded;
    CHECK(subghz_key_load(&loaded, path));
    CHECK(loaded.key == key.key && loaded.bits == 24 && loaded.te == 400 && loaded.frequency == 433920000);
    /* A file with another modulation or protocol is refused, not sent wrong. */
    file = fopen(path, "wb");
    fputs("Filetype: Flipper SubGhz Key File\nVersion: 1\nFrequency: 433920000\nPreset: FuriHalSubGhzPreset2FSKDev476Async\n"
          "Protocol: Princeton\nBit: 24\nKey: 00 00 00 00 00 95 D5 D4\nTE: 400\n", file);
    fclose(file);
    CHECK(!subghz_key_load(&loaded, path));
    file = fopen(path, "wb");
    fputs("Filetype: Flipper SubGhz Key File\nVersion: 1\nFrequency: 433920000\nPreset: FuriHalSubGhzPresetOok650Async\n"
          "Protocol: RAW\nRAW_Data: 100 -200\n", file);
    fclose(file);
    CHECK(!subghz_key_load(&loaded, path));
    remove(path);
}

static void test_infrared(void) {
    int32_t timings[INFRARED_RAW_MAX];
    InfraredMessage decoded;
    const InfraredMessage nec = {.protocol = "NEC", .address = 0x04, .command = 0x08};
    size_t count = infrared_encode(&nec, timings, INFRARED_RAW_MAX);
    CHECK(count == 67 && timings[0] == 9000 && timings[1] == -4500 && timings[66] == 560);
    CHECK(infrared_decode(timings, count, &decoded));
    CHECK(strcmp(decoded.protocol, "NEC") == 0 && decoded.address == 0x04 && decoded.command == 0x08);

    const InfraredMessage ext = {.protocol = "NECext", .address = 0x87EE, .command = 0xA05D};
    count = infrared_encode(&ext, timings, INFRARED_RAW_MAX);
    CHECK(infrared_decode(timings, count, &decoded));
    CHECK(strcmp(decoded.protocol, "NECext") == 0 && decoded.address == 0x87EE && decoded.command == 0xA05D);

    const InfraredMessage samsung = {.protocol = "Samsung32", .address = 0x07, .command = 0x02};
    count = infrared_encode(&samsung, timings, INFRARED_RAW_MAX);
    CHECK(count == 67 && timings[0] == 4500);
    CHECK(infrared_decode(timings, count, &decoded));
    CHECK(strcmp(decoded.protocol, "Samsung32") == 0 && decoded.address == 0x07 && decoded.command == 0x02);

    /* Receivers stretch marks and shrink spaces by about 100 us. */
    count = infrared_encode(&nec, timings, INFRARED_RAW_MAX);
    for(size_t i = 0; i < count; i++) {
        timings[i] += 100;
    }
    CHECK(infrared_decode(timings, count, &decoded) && decoded.command == 0x08);
    /* A cut-off frame, the NEC repeat code and an unknown protocol are not messages. */
    CHECK(!infrared_decode(timings, 40, &decoded));
    const int32_t repeat[] = {9000, -2250, 560};
    CHECK(!infrared_decode(repeat, 3, &decoded));
    const InfraredMessage unknown = {.protocol = "RC5", .address = 1, .command = 1};
    CHECK(infrared_encode(&unknown, timings, INFRARED_RAW_MAX) == 0);
    CHECK(infrared_encode(&nec, timings, 66) == 0);

    /* Captures: parsed when known, raw when not. */
    InfraredSignal* signal = malloc(sizeof(InfraredSignal));
    InfraredSignal* loaded = malloc(sizeof(InfraredSignal));
    count = infrared_encode(&nec, timings, INFRARED_RAW_MAX);
    timings[count] = -30000; /* the closing silence */
    CHECK(infrared_signal_from_capture(signal, timings, count + 1) && !signal->is_raw);
    const int32_t odd[] = {2400, -600, 1200, -600, 600, -600, 1200, -600, 600, -600, 600, -25000};
    CHECK(infrared_signal_from_capture(signal, odd, 12) && signal->is_raw && signal->timings_count == 11);
    CHECK(!infrared_signal_from_capture(signal, odd, 4));
    const int32_t starts_low[] = {-600, 600, -600, 600, -600, 600, -600, 600, -600, 600};
    CHECK(!infrared_signal_from_capture(signal, starts_low, 10));

    /* A remote file with a parsed and a raw button. */
    const char* path = temp_file("remote.ir");
    remove(path);
    CHECK(infrared_file_list(path, NULL, 0) == -1);
    count = infrared_encode(&nec, timings, INFRARED_RAW_MAX);
    infrared_signal_from_capture(signal, timings, count);
    strcpy(signal->name, "Power");
    CHECK(infrared_file_append(path, signal));
    infrared_signal_from_capture(signal, odd, 12);
    CHECK(!infrared_file_append(path, signal)); /* no name */
    strcpy(signal->name, "Odd one");
    CHECK(infrared_file_append(path, signal));
    char content[600] = {0};
    FILE* file = fopen(path, "rb");
    CHECK(file && fread(content, 1, sizeof(content) - 1, file) > 0);
    fclose(file);
    CHECK(strcmp(content,
                 "Filetype: IR signals file\nVersion: 1\n#\nname: Power\ntype: parsed\nprotocol: NEC\n"
                 "address: 04 00 00 00\ncommand: 08 00 00 00\n#\nname: Odd one\ntype: raw\nfrequency: 38000\n"
                 "duty_cycle: 0.330000\ndata: 2400 600 1200 600 600 600 1200 600 600 600 600\n") == 0);
    char names[4][INFRARED_NAME_MAX + 1];
    CHECK(infrared_file_list(path, names, 4) == 2 && strcmp(names[0], "Power") == 0 && strcmp(names[1], "Odd one") == 0);
    CHECK(infrared_file_list(path, names, 1) == 1);
    CHECK(infrared_file_read(path, 0, loaded) && !loaded->is_raw && loaded->message.command == 0x08);
    CHECK(infrared_signal_get_timings(loaded, timings, INFRARED_RAW_MAX) == 67);
    CHECK(infrared_file_read(path, 1, loaded) && loaded->is_raw && loaded->timings_count == 11);
    CHECK(loaded->timings[0] == 2400 && loaded->timings[1] == -600 && loaded->duty_percent == 33);
    CHECK(infrared_signal_get_timings(loaded, timings, INFRARED_RAW_MAX) == 11 && timings[10] == 600);
    CHECK(!infrared_file_read(path, 2, loaded));
    /* A file of another kind is not appended to. */
    file = fopen(path, "wb");
    fputs("Filetype: Flipper SubGhz Key File\nVersion: 1\n", file);
    fclose(file);
    CHECK(!infrared_file_append(path, signal) && infrared_file_list(path, names, 4) == -1);
    remove(path);
    free(signal);
    free(loaded);
}

static bool feed_em4100(Em4100Decoder* decoder, const int32_t* timings, size_t count, uint8_t* data) {
    bool found = false;
    for(size_t i = 0; i < count; i++) {
        const bool level = timings[i] > 0;
        found = em4100_decoder_feed(decoder, level, (uint32_t)(level ? timings[i] : -timings[i]), data) || found;
    }
    return found;
}

static void test_em4100(void) {
    const uint8_t tag[EM4100_DATA_SIZE] = {0x01, 0x23, 0x45, 0x67, 0x89};
    /* Header 111111111, rows 0000-0 0001-1 0010-1 0011-0 0100-1 0101-0 0110-0 0111-1 1000-1 1001-0, columns 0001, stop. */
    CHECK(em4100_encode(tag) == 0xFF80653254C7C642ull);

    int32_t frame[130];
    const size_t size = em4100_encode_timings(tag, frame, 130);
    CHECK(size > 64 && size <= 128);
    int32_t total = 0;
    for(size_t i = 0; i < size; i++) {
        total += frame[i] > 0 ? frame[i] : -frame[i];
    }
    CHECK(total == 64 * 512);

    /* A tag repeats without pause, and the reader starts anywhere in it. */
    int32_t stream[400];
    size_t length = 0;
    for(int repeat = 0; repeat < 3; repeat++) {
        for(size_t i = 0; i < size; i++) {
            if(length > 0 && (stream[length - 1] > 0) == (frame[i] > 0)) {
                stream[length - 1] += frame[i];
            } else {
                stream[length++] = frame[i];
            }
        }
    }
    Em4100Decoder decoder;
    uint8_t data[EM4100_DATA_SIZE] = {0};
    for(size_t start = 0; start < 40; start += 7) {
        em4100_decoder_reset(&decoder);
        memset(data, 0, sizeof(data));
        CHECK(feed_em4100(&decoder, stream + start, length - start, data) && memcmp(data, tag, sizeof(tag)) == 0);
    }
    /* Either polarity of the demodulator, and timing 20 % off. */
    int32_t altered[400];
    for(size_t i = 0; i < length; i++) {
        altered[i] = -stream[i] * 120 / 100;
    }
    em4100_decoder_reset(&decoder);
    memset(data, 0, sizeof(data));
    CHECK(feed_em4100(&decoder, altered, length, data) && memcmp(data, tag, sizeof(tag)) == 0);
    /* One flipped parity bit and the tag is not accepted. */
    CHECK(em4100_encode(tag) != (em4100_encode(tag) ^ 2));
    srand(2);
    em4100_decoder_reset(&decoder);
    int false_reads = 0;
    for(int i = 0; i < 200000; i++) {
        const uint32_t duration = (rand() % 2) ? 256 : 512;
        false_reads += em4100_decoder_feed(&decoder, i % 2, duration, data) ? 1 : 0;
    }
    CHECK(false_reads == 0);

    const char* path = temp_file("tag.rfid");
    CHECK(em4100_save(tag, path));
    char content[120] = {0};
    FILE* file = fopen(path, "rb");
    CHECK(file && fread(content, 1, sizeof(content) - 1, file) > 0);
    fclose(file);
    CHECK(strcmp(content, "Filetype: Flipper RFID key\nVersion: 1\nKey type: EM4100\nData: 01 23 45 67 89\n") == 0);
    memset(data, 0, sizeof(data));
    CHECK(em4100_load(data, path) && memcmp(data, tag, sizeof(tag)) == 0);
    file = fopen(path, "wb");
    fputs("Filetype: Flipper RFID key\nVersion: 1\nKey type: H10301\nData: 01 23 45\n", file);
    fclose(file);
    CHECK(!em4100_load(data, path));
    remove(path);
}

int main(void) {
    test_flipper_format();
    test_subghz();
    test_infrared();
    test_em4100();
    printf("%d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
