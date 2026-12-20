#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Parser for the requests the phone sends: one flat JSON object whose values
 * are strings, integers, booleans or null. Nested arrays and objects are
 * accepted and skipped (their field reads back as JsonTypeOther).
 *
 * Parsing happens in place: the text is modified (strings are unescaped and
 * terminated inside the buffer) and the fields point into it, so the buffer
 * must stay alive for as long as the JsonObject is used.
 */
#define JSON_READER_MAX_FIELDS 12

typedef enum {
    JsonTypeString,
    JsonTypeInt,
    JsonTypeBool,
    JsonTypeNull,
    JsonTypeOther,
} JsonType;

typedef struct {
    const char* key;
    JsonType type;
    const char* string; /* JsonTypeString */
    int32_t integer; /* JsonTypeInt; also 0/1 for JsonTypeBool */
} JsonField;

typedef struct {
    JsonField fields[JSON_READER_MAX_FIELDS];
    size_t count;
} JsonObject;

/** `text` must be NUL-terminated. Returns false if it is not one well-formed object. */
bool json_parse_object(char* text, JsonObject* object);

const JsonField* json_get(const JsonObject* object, const char* key);
const char* json_get_string(const JsonObject* object, const char* key, const char* fallback);
bool json_get_int(const JsonObject* object, const char* key, int32_t* value);
bool json_get_bool(const JsonObject* object, const char* key, bool fallback);

#ifdef __cplusplus
}
#endif
