#include "json_writer.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static bool json_reserve(JsonWriter* writer, size_t extra) {
    if(writer->failed) {
        return false;
    }
    const size_t needed = writer->size + extra + 1;
    if(needed <= writer->capacity) {
        return true;
    }
    size_t capacity = writer->capacity ? writer->capacity : 128;
    while(capacity < needed) {
        capacity *= 2;
    }
    char* data = realloc(writer->data, capacity);
    if(!data) {
        writer->failed = true;
        return false;
    }
    writer->data = data;
    writer->capacity = capacity;
    return true;
}

static void json_raw(JsonWriter* writer, const char* text, size_t length) {
    if(!json_reserve(writer, length)) {
        return;
    }
    memcpy(writer->data + writer->size, text, length);
    writer->size += length;
    writer->data[writer->size] = '\0';
}

/* Called before every value: writes the separating comma when one is due. */
static void json_before_value(JsonWriter* writer) {
    if(writer->after_key) {
        writer->after_key = false;
        return;
    }
    if(!writer->first[writer->depth]) {
        json_raw(writer, ",", 1);
    }
    writer->first[writer->depth] = false;
}

static void json_open(JsonWriter* writer, char bracket) {
    json_before_value(writer);
    if(writer->depth >= JSON_WRITER_MAX_DEPTH) {
        writer->failed = true;
        return;
    }
    json_raw(writer, &bracket, 1);
    writer->depth++;
    writer->first[writer->depth] = true;
}

static void json_close(JsonWriter* writer, char bracket) {
    if(writer->depth == 0) {
        writer->failed = true;
        return;
    }
    writer->depth--;
    writer->after_key = false;
    json_raw(writer, &bracket, 1);
}

void json_writer_init(JsonWriter* writer) {
    memset(writer, 0, sizeof(*writer));
    writer->first[0] = true;
    json_reserve(writer, 0);
    if(writer->data) {
        writer->data[0] = '\0';
    }
}

void json_writer_free(JsonWriter* writer) {
    free(writer->data);
    memset(writer, 0, sizeof(*writer));
}

void json_writer_reset(JsonWriter* writer) {
    writer->size = 0;
    writer->depth = 0;
    writer->after_key = false;
    writer->failed = (writer->data == NULL);
    writer->first[0] = true;
    if(writer->data) {
        writer->data[0] = '\0';
    }
}

const char* json_writer_cstr(const JsonWriter* writer) {
    return writer->data ? writer->data : "";
}

size_t json_writer_size(const JsonWriter* writer) {
    return writer->size;
}

bool json_writer_ok(const JsonWriter* writer) {
    return !writer->failed && writer->depth == 0 && !writer->after_key;
}

void json_object_begin(JsonWriter* writer) {
    json_open(writer, '{');
}

void json_object_end(JsonWriter* writer) {
    json_close(writer, '}');
}

void json_array_begin(JsonWriter* writer) {
    json_open(writer, '[');
}

void json_array_end(JsonWriter* writer) {
    json_close(writer, ']');
}

/* Length of the valid UTF-8 sequence starting at s, or 0 if it is not one. */
static size_t utf8_sequence_length(const unsigned char* s) {
    if(s[0] < 0x80) {
        return 1;
    }
    size_t length;
    uint32_t code;
    if((s[0] & 0xE0) == 0xC0) {
        length = 2;
        code = s[0] & 0x1F;
    } else if((s[0] & 0xF0) == 0xE0) {
        length = 3;
        code = s[0] & 0x0F;
    } else if((s[0] & 0xF8) == 0xF0) {
        length = 4;
        code = s[0] & 0x07;
    } else {
        return 0;
    }
    for(size_t i = 1; i < length; i++) {
        if((s[i] & 0xC0) != 0x80) {
            return 0; /* also catches the terminator */
        }
        code = (code << 6) | (s[i] & 0x3F);
    }
    static const uint32_t minimum[5] = {0, 0, 0x80, 0x800, 0x10000};
    if(code < minimum[length] || code > 0x10FFFF || (code >= 0xD800 && code <= 0xDFFF)) {
        return 0;
    }
    return length;
}

static void json_string_body(JsonWriter* writer, const char* value) {
    json_raw(writer, "\"", 1);
    const unsigned char* s = (const unsigned char*)value;
    while(*s) {
        const unsigned char c = *s;
        if(c == '"') {
            json_raw(writer, "\\\"", 2);
            s++;
        } else if(c == '\\') {
            json_raw(writer, "\\\\", 2);
            s++;
        } else if(c == '\n') {
            json_raw(writer, "\\n", 2);
            s++;
        } else if(c == '\r') {
            json_raw(writer, "\\r", 2);
            s++;
        } else if(c == '\t') {
            json_raw(writer, "\\t", 2);
            s++;
        } else if(c < 0x20) {
            char escape[8];
            snprintf(escape, sizeof(escape), "\\u%04x", c);
            json_raw(writer, escape, 6);
            s++;
        } else {
            const size_t length = utf8_sequence_length(s);
            if(length == 0) {
                json_raw(writer, "?", 1);
                s++;
            } else {
                json_raw(writer, (const char*)s, length);
                s += length;
            }
        }
    }
    json_raw(writer, "\"", 1);
}

void json_key(JsonWriter* writer, const char* key) {
    json_before_value(writer);
    json_string_body(writer, key ? key : "");
    json_raw(writer, ":", 1);
    writer->after_key = true;
}

void json_string(JsonWriter* writer, const char* value) {
    if(!value) {
        json_null(writer);
        return;
    }
    json_before_value(writer);
    json_string_body(writer, value);
}

void json_int(JsonWriter* writer, int32_t value) {
    char text[16];
    const int length = snprintf(text, sizeof(text), "%ld", (long)value);
    json_before_value(writer);
    json_raw(writer, text, (size_t)length);
}

void json_bool(JsonWriter* writer, bool value) {
    json_before_value(writer);
    if(value) {
        json_raw(writer, "true", 4);
    } else {
        json_raw(writer, "false", 5);
    }
}

void json_null(JsonWriter* writer) {
    json_before_value(writer);
    json_raw(writer, "null", 4);
}

void json_kv_string(JsonWriter* writer, const char* key, const char* value) {
    json_key(writer, key);
    json_string(writer, value);
}

void json_kv_int(JsonWriter* writer, const char* key, int32_t value) {
    json_key(writer, key);
    json_int(writer, value);
}

void json_kv_bool(JsonWriter* writer, const char* key, bool value) {
    json_key(writer, key);
    json_bool(writer, value);
}
