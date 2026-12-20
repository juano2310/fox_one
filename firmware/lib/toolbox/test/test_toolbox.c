/* Host tests for the protocol code. Build and run on a PC:
 *
 *     cc -std=c11 -Wall -Wextra -I.. test_toolbox.c ../json_writer.c ../json_reader.c ../frame_codec.c -o test_toolbox
 *     ./test_toolbox
 *
 * The frame vector here is the same one test/frame_codec_test.dart checks in the app.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "frame_codec.h"
#include "json_reader.h"
#include "json_writer.h"

static int failures = 0;
static int checks = 0;

#define CHECK(condition)                                                    \
    do {                                                                    \
        checks++;                                                           \
        if(!(condition)) {                                                  \
            failures++;                                                     \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #condition);     \
        }                                                                   \
    } while(0)

#define CHECK_STR(actual, expected)                                                        \
    do {                                                                                   \
        checks++;                                                                          \
        if(strcmp((actual), (expected)) != 0) {                                            \
            failures++;                                                                    \
            printf("FAIL %s:%d:\n  got      %s\n  expected %s\n", __FILE__, __LINE__, (actual), (expected)); \
        }                                                                                  \
    } while(0)

static void test_writer(void) {
    JsonWriter w;
    json_writer_init(&w);

    json_object_begin(&w);
    json_kv_int(&w, "id", 1);
    json_kv_string(&w, "cmd", "sys.ping");
    json_object_end(&w);
    CHECK(json_writer_ok(&w));
    CHECK_STR(json_writer_cstr(&w), "{\"id\":1,\"cmd\":\"sys.ping\"}");

    json_writer_reset(&w);
    json_object_begin(&w);
    json_kv_string(&w, "evt", "gui.view");
    json_kv_int(&w, "vid", 3);
    json_key(&w, "view");
    json_object_begin(&w);
    json_kv_string(&w, "type", "submenu");
    json_key(&w, "items");
    json_array_begin(&w);
    for(int i = 0; i < 2; i++) {
        json_object_begin(&w);
        json_kv_string(&w, "l", i == 0 ? "Read" : "Saved");
        json_kv_int(&w, "i", i);
        json_object_end(&w);
    }
    json_array_end(&w);
    json_kv_bool(&w, "live", false);
    json_key(&w, "none");
    json_null(&w);
    json_object_end(&w);
    json_object_end(&w);
    CHECK(json_writer_ok(&w));
    CHECK_STR(
        json_writer_cstr(&w),
        "{\"evt\":\"gui.view\",\"vid\":3,\"view\":{\"type\":\"submenu\",\"items\":"
        "[{\"l\":\"Read\",\"i\":0},{\"l\":\"Saved\",\"i\":1}],\"live\":false,\"none\":null}}");

    /* escaping, UTF-8 pass-through, invalid bytes replaced */
    json_writer_reset(&w);
    json_object_begin(&w);
    json_kv_string(&w, "a", "q\"b\\s\nt\tc\x01");
    json_kv_string(&w, "b", "Se\xC3\xB1" "al \xE2\x9C\x93");
    json_kv_string(&w, "c", "bad\xFF" "byte\xC3");
    json_kv_string(&w, "d", NULL);
    json_kv_int(&w, "e", -2147483647 - 1);
    json_object_end(&w);
    CHECK(json_writer_ok(&w));
    CHECK_STR(
        json_writer_cstr(&w),
        "{\"a\":\"q\\\"b\\\\s\\nt\\tc\\u0001\",\"b\":\"Se\xC3\xB1" "al \xE2\x9C\x93\",\"c\":\"bad?byte?\",\"d\":null,\"e\":-2147483648}");

    /* empty containers, arrays of scalars */
    json_writer_reset(&w);
    json_object_begin(&w);
    json_key(&w, "apps");
    json_array_begin(&w);
    json_array_end(&w);
    json_key(&w, "n");
    json_array_begin(&w);
    json_int(&w, 1);
    json_int(&w, 2);
    json_string(&w, "x");
    json_array_end(&w);
    json_object_end(&w);
    CHECK_STR(json_writer_cstr(&w), "{\"apps\":[],\"n\":[1,2,\"x\"]}");

    /* an unbalanced document is reported */
    json_writer_reset(&w);
    json_object_begin(&w);
    CHECK(!json_writer_ok(&w));

    json_writer_free(&w);
}

static void test_reader(void) {
    JsonObject o;
    int32_t n = 0;

    char a[] = " {\"id\": 12, \"cmd\":\"gui.event\",\"vid\":7,\"t\":\"select\",\"i\":-3,\"on\":true,\"off\":false,\"z\":null} ";
    CHECK(json_parse_object(a, &o));
    CHECK(o.count == 8);
    CHECK(json_get_int(&o, "id", &n) && n == 12);
    CHECK_STR(json_get_string(&o, "cmd", ""), "gui.event");
    CHECK_STR(json_get_string(&o, "t", ""), "select");
    CHECK(json_get_int(&o, "i", &n) && n == -3);
    CHECK(json_get_bool(&o, "on", false) == true);
    CHECK(json_get_bool(&o, "off", true) == false);
    CHECK(json_get(&o, "z") && json_get(&o, "z")->type == JsonTypeNull);
    CHECK(json_get(&o, "missing") == NULL);
    CHECK_STR(json_get_string(&o, "missing", "dflt"), "dflt");
    CHECK(!json_get_int(&o, "cmd", &n)); /* wrong type */

    /* escapes, including \u and a surrogate pair, and raw UTF-8 */
    char b[] = "{\"v\":\"a\\\"b\\\\c\\/d\\n\\u00f1\\u2713\\ud83d\\ude00 Se\xC3\xB1" "al\",\"k\":\"\"}";
    CHECK(json_parse_object(b, &o));
    CHECK_STR(json_get_string(&o, "v", ""), "a\"b\\c/d\n\xC3\xB1\xE2\x9C\x93\xF0\x9F\x98\x80 Se\xC3\xB1" "al");
    CHECK_STR(json_get_string(&o, "k", "x"), "");

    /* nested values are skipped, later fields still parse */
    char c[] = "{\"a\":{\"x\":[1,2,{\"y\":\"}\"}]},\"b\":[\"]\",2],\"c\":5}";
    CHECK(json_parse_object(c, &o));
    CHECK(json_get(&o, "a")->type == JsonTypeOther);
    CHECK(json_get(&o, "b")->type == JsonTypeOther);
    CHECK(json_get_int(&o, "c", &n) && n == 5);

    char d[] = "{}";
    CHECK(json_parse_object(d, &o) && o.count == 0);

    /* malformed input is rejected */
    const char* bad[] = {
        "",
        "[1,2]",
        "{\"a\":1",
        "{\"a\" 1}",
        "{\"a\":1,}",
        "{a:1}",
        "{\"a\":1.5}",
        "{\"a\":\"unterminated}",
        "{\"a\":\"\\x\"}",
        "{\"a\":\"\\ud83d\"}",
        "{\"a\":99999999999}",
        "{\"a\":1} trailing",
        "{\"a\":tru}",
    };
    for(size_t i = 0; i < sizeof(bad) / sizeof(bad[0]); i++) {
        char buffer[64];
        snprintf(buffer, sizeof(buffer), "%s", bad[i]);
        checks++;
        if(json_parse_object(buffer, &o)) {
            failures++;
            printf("FAIL accepted malformed input: %s\n", bad[i]);
        }
    }

    /* more fields than the table holds: the first ones are kept, the parse still succeeds */
    char many[256] = "{";
    for(int i = 0; i < JSON_READER_MAX_FIELDS + 3; i++) {
        char field[16];
        snprintf(field, sizeof(field), "%s\"k%d\":%d", i ? "," : "", i, i);
        strcat(many, field);
    }
    strcat(many, "}");
    CHECK(json_parse_object(many, &o));
    CHECK(o.count == JSON_READER_MAX_FIELDS);
    CHECK(json_get_int(&o, "k0", &n) && n == 0);
}

typedef struct {
    int count;
    char last[128];
    size_t last_length;
} Frames;

static void on_frame(char* payload, size_t length, void* context) {
    Frames* frames = context;
    frames->count++;
    frames->last_length = length;
    snprintf(frames->last, sizeof(frames->last), "%s", payload);
}

static void test_frames(void) {
    /* The shared vector: {"id":1,"cmd":"sys.ping"} is 25 bytes -> F1 19 00 ... */
    const char* json = "{\"id\":1,\"cmd\":\"sys.ping\"}";
    uint8_t header[FRAME_HEADER_SIZE];
    CHECK(frame_encode_header(header, strlen(json)));
    CHECK(header[0] == 0xF1 && header[1] == 0x19 && header[2] == 0x00);
    CHECK(!frame_encode_header(header, 0));
    CHECK(!frame_encode_header(header, 70000));
    CHECK(frame_encode_header(header, 300) && header[1] == 0x2C && header[2] == 0x01);

    uint8_t wire[64];
    frame_encode_header(wire, strlen(json));
    memcpy(wire + FRAME_HEADER_SIZE, json, strlen(json));
    const size_t wire_length = FRAME_HEADER_SIZE + strlen(json);

    char storage[101];
    FrameDecoder decoder;
    Frames frames = {0};
    frame_decoder_init(&decoder, storage, 100);

    /* whole frame at once */
    frame_decoder_feed(&decoder, wire, wire_length, on_frame, &frames);
    CHECK(frames.count == 1);
    CHECK_STR(frames.last, json);
    CHECK(frames.last_length == strlen(json));

    /* one byte at a time */
    for(size_t i = 0; i < wire_length; i++) {
        frame_decoder_feed(&decoder, wire + i, 1, on_frame, &frames);
    }
    CHECK(frames.count == 2);

    /* two frames back to back, with noise in front */
    uint8_t both[160];
    size_t n = 0;
    both[n++] = 0x00;
    both[n++] = 'A';
    memcpy(both + n, wire, wire_length);
    n += wire_length;
    memcpy(both + n, wire, wire_length);
    n += wire_length;
    frame_decoder_feed(&decoder, both, n, on_frame, &frames);
    CHECK(frames.count == 4);
    CHECK(decoder.dropped_bytes == 2);

    /* a frame longer than the buffer is skipped and the next one still decodes */
    uint8_t big[3] = {0xF1, 0xFF, 0x7F};
    frame_decoder_feed(&decoder, big, sizeof(big), on_frame, &frames);
    CHECK(decoder.oversize_frames == 1);
    frame_decoder_feed(&decoder, wire, wire_length, on_frame, &frames);
    CHECK(frames.count == 5);

    /* busy only between the first byte of a frame and its last */
    CHECK(!frame_decoder_busy(&decoder));
    frame_decoder_feed(&decoder, wire, 1, on_frame, &frames);
    CHECK(frame_decoder_busy(&decoder));
    frame_decoder_feed(&decoder, wire + 1, 10, on_frame, &frames);
    CHECK(frame_decoder_busy(&decoder));
    /* the rest never comes: after a reset the next frame decodes whole */
    frame_decoder_reset(&decoder);
    CHECK(!frame_decoder_busy(&decoder));
    frame_decoder_feed(&decoder, wire, wire_length, on_frame, &frames);
    CHECK(frames.count == 6 && !frame_decoder_busy(&decoder));

    /* a decoded frame parses as a request */
    JsonObject o;
    int32_t id = 0;
    CHECK(json_parse_object(frames.last, &o));
    CHECK(json_get_int(&o, "id", &id) && id == 1);
    CHECK_STR(json_get_string(&o, "cmd", ""), "sys.ping");
}

int main(void) {
    test_writer();
    test_reader();
    test_frames();
    printf("%d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
