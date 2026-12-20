#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * A small streaming JSON writer. No tree is built: values are appended to a
 * growing buffer in the order they are written.
 *
 *     json_object_begin(w);
 *     json_kv_string(w, "type", "submenu");
 *     json_key(w, "items");
 *     json_array_begin(w);
 *     ...
 *     json_array_end(w);
 *     json_object_end(w);
 *
 * Plain C with no RTOS dependency, so it also builds on a PC (see test/).
 */
#define JSON_WRITER_MAX_DEPTH 8

typedef struct {
    char* data;
    size_t size;
    size_t capacity;
    uint8_t depth;
    bool first[JSON_WRITER_MAX_DEPTH + 1]; /* no value written yet at this depth */
    bool after_key;
    bool failed; /* out of memory or nesting too deep; output is not valid */
} JsonWriter;

void json_writer_init(JsonWriter* writer);
void json_writer_free(JsonWriter* writer);
void json_writer_reset(JsonWriter* writer);

const char* json_writer_cstr(const JsonWriter* writer);
size_t json_writer_size(const JsonWriter* writer);
bool json_writer_ok(const JsonWriter* writer);

void json_object_begin(JsonWriter* writer);
void json_object_end(JsonWriter* writer);
void json_array_begin(JsonWriter* writer);
void json_array_end(JsonWriter* writer);

/** Write an object key. The next call must write its value. */
void json_key(JsonWriter* writer, const char* key);

/** Write a string value, escaped. NULL is written as null. Bytes that are not valid UTF-8 become '?'. */
void json_string(JsonWriter* writer, const char* value);
void json_int(JsonWriter* writer, int32_t value);
void json_bool(JsonWriter* writer, bool value);
void json_null(JsonWriter* writer);

void json_kv_string(JsonWriter* writer, const char* key, const char* value);
void json_kv_int(JsonWriter* writer, const char* key, int32_t value);
void json_kv_bool(JsonWriter* writer, const char* key, bool value);

#ifdef __cplusplus
}
#endif
