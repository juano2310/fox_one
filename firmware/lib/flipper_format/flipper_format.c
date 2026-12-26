#include "flipper_format.h"

#include <ctype.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct FlipperFormat {
    char* text;
    size_t length;
    size_t capacity;
    size_t cursor; /* where the next read starts searching */
};

FlipperFormat* flipper_format_alloc(void) {
    FlipperFormat* format = calloc(1, sizeof(FlipperFormat));
    if(format) {
        format->capacity = 256;
        format->text = calloc(1, format->capacity);
        if(!format->text) {
            free(format);
            format = NULL;
        }
    }
    return format;
}

void flipper_format_free(FlipperFormat* format) {
    if(format) {
        free(format->text);
        free(format);
    }
}

static bool reserve(FlipperFormat* format, size_t extra) {
    const size_t needed = format->length + extra + 1;
    if(needed > FLIPPER_FORMAT_MAX_SIZE) {
        return false;
    }
    if(needed > format->capacity) {
        size_t capacity = format->capacity;
        while(capacity < needed) {
            capacity *= 2;
        }
        char* text = realloc(format->text, capacity);
        if(!text) {
            return false;
        }
        format->text = text;
        format->capacity = capacity;
    }
    return true;
}

static bool append(FlipperFormat* format, const char* fmt, ...) __attribute__((format(printf, 2, 3)));

static bool append(FlipperFormat* format, const char* fmt, ...) {
    va_list args;
    va_start(args, fmt);
    const int size = vsnprintf(NULL, 0, fmt, args);
    va_end(args);
    if(size < 0 || !reserve(format, (size_t)size)) {
        return false;
    }
    va_start(args, fmt);
    vsnprintf(format->text + format->length, (size_t)size + 1, fmt, args);
    va_end(args);
    format->length += (size_t)size;
    return true;
}

void flipper_format_set_text(FlipperFormat* format, const char* text) {
    format->length = 0;
    format->cursor = 0;
    format->text[0] = '\0';
    append(format, "%s", text);
}

const char* flipper_format_get_text(const FlipperFormat* format) {
    return format->text;
}

void flipper_format_rewind(FlipperFormat* format) {
    format->cursor = 0;
}

/* Flipper apps name card files "/ext/...". On the board the card is mounted
 * there; the PC build passes its card folder in FURI_HAL_SD_MOUNT_POINT, and
 * such paths are moved into it. */
static FILE* open_path(const char* path, const char* mode) {
#ifdef FURI_HAL_SD_MOUNT_POINT
    if(strncmp(path, "/ext/", 5) == 0 && strcmp(FURI_HAL_SD_MOUNT_POINT, "/ext") != 0) {
        char mapped[512];
        snprintf(mapped, sizeof(mapped), "%s%s", FURI_HAL_SD_MOUNT_POINT, path + 4);
        return fopen(mapped, mode);
    }
#endif
    return fopen(path, mode);
}

bool flipper_format_load(FlipperFormat* format, const char* path) {
    FILE* file = open_path(path, "rb");
    if(!file) {
        return false;
    }
    format->length = 0;
    format->cursor = 0;
    format->text[0] = '\0';
    bool ok = true;
    char chunk[256];
    size_t count;
    while(ok && (count = fread(chunk, 1, sizeof(chunk), file)) > 0) {
        ok = reserve(format, count);
        if(ok) {
            memcpy(format->text + format->length, chunk, count);
            format->length += count;
            format->text[format->length] = '\0';
        }
    }
    fclose(file);
    /* A NUL inside the file would hide what follows it. */
    return ok && strlen(format->text) == format->length;
}

bool flipper_format_save(const FlipperFormat* format, const char* path) {
    FILE* file = open_path(path, "wb");
    if(!file) {
        return false;
    }
    const bool written = fwrite(format->text, 1, format->length, file) == format->length;
    return (fclose(file) == 0) && written;
}

/* ---- writing ---- */

static bool key_is_valid(const char* text) {
    return text && text[0] != '\0' && !strpbrk(text, ":\r\n");
}

static bool value_is_valid(const char* text) {
    return text && !strpbrk(text, "\r\n");
}

bool flipper_format_write_string(FlipperFormat* format, const char* key, const char* value) {
    return key_is_valid(key) && value_is_valid(value) && append(format, "%s: %s\n", key, value);
}

bool flipper_format_write_uint32(FlipperFormat* format, const char* key, uint32_t value) {
    return key_is_valid(key) && append(format, "%s: %lu\n", key, (unsigned long)value);
}

bool flipper_format_write_header(FlipperFormat* format, const char* filetype, uint32_t version) {
    return flipper_format_write_string(format, "Filetype", filetype) &&
           flipper_format_write_uint32(format, "Version", version);
}

bool flipper_format_write_comment(FlipperFormat* format, const char* text) {
    if(!value_is_valid(text)) {
        return false;
    }
    return text[0] ? append(format, "# %s\n", text) : append(format, "#\n");
}

bool flipper_format_write_hex(FlipperFormat* format, const char* key, const uint8_t* data, size_t size) {
    if(!key_is_valid(key) || !append(format, "%s:", key)) {
        return false;
    }
    for(size_t i = 0; i < size; i++) {
        if(!append(format, " %02X", data[i])) {
            return false;
        }
    }
    return append(format, "\n");
}

bool flipper_format_write_uint32_array(FlipperFormat* format, const char* key, const uint32_t* values, size_t count) {
    if(!key_is_valid(key) || !append(format, "%s:", key)) {
        return false;
    }
    for(size_t i = 0; i < count; i++) {
        if(!append(format, " %lu", (unsigned long)values[i])) {
            return false;
        }
    }
    return append(format, "\n");
}

/* ---- reading ---- */

/* Finds the next "key:" line at or after the cursor. On success *value points
 * at the value (leading spaces skipped), *value_length is its length without
 * the line end, and the cursor moves past the line. */
static bool find(FlipperFormat* format, const char* key, const char** value, size_t* value_length) {
    const size_t key_length = strlen(key);
    size_t position = format->cursor;
    while(position < format->length) {
        const char* line = format->text + position;
        const char* end = strchr(line, '\n');
        const size_t line_length = end ? (size_t)(end - line) : format->length - position;
        const size_t next = position + line_length + (end ? 1 : 0);
        if(line_length > key_length && strncmp(line, key, key_length) == 0 && line[key_length] == ':') {
            const char* start = line + key_length + 1;
            size_t length = line_length - key_length - 1;
            while(length > 0 && (*start == ' ' || *start == '\t')) {
                start++;
                length--;
            }
            while(length > 0 && (start[length - 1] == '\r' || start[length - 1] == ' ')) {
                length--;
            }
            *value = start;
            *value_length = length;
            format->cursor = next;
            return true;
        }
        position = next;
    }
    return false;
}

bool flipper_format_read_string(FlipperFormat* format, const char* key, char* value, size_t value_size) {
    const char* start;
    size_t length;
    if(value_size == 0 || !find(format, key, &start, &length) || length >= value_size) {
        return false;
    }
    memcpy(value, start, length);
    value[length] = '\0';
    return true;
}

/* Parses one unsigned number in `base` from a token of exactly `length` characters. */
static bool parse_number(const char* token, size_t length, int base, uint32_t* out) {
    char buffer[12];
    if(length == 0 || length >= sizeof(buffer) || !isxdigit((unsigned char)token[0])) {
        return false;
    }
    memcpy(buffer, token, length);
    buffer[length] = '\0';
    char* end = NULL;
    const unsigned long long parsed = strtoull(buffer, &end, base);
    if(*end != '\0' || parsed > 0xFFFFFFFFull) {
        return false;
    }
    *out = (uint32_t)parsed;
    return true;
}

/* Splits a value into space-separated numbers. */
static bool read_numbers(const char* start, size_t length, int base, uint32_t* values, size_t max, size_t* count) {
    size_t found = 0;
    size_t i = 0;
    while(i < length) {
        while(i < length && start[i] == ' ') {
            i++;
        }
        size_t token = i;
        while(i < length && start[i] != ' ') {
            i++;
        }
        if(i == token) {
            break;
        }
        if(found >= max || !parse_number(start + token, i - token, base, &values[found])) {
            return false;
        }
        found++;
    }
    *count = found;
    return found > 0;
}

bool flipper_format_read_uint32(FlipperFormat* format, const char* key, uint32_t* value) {
    const char* start;
    size_t length;
    size_t count = 0;
    return find(format, key, &start, &length) && read_numbers(start, length, 10, value, 1, &count);
}

bool flipper_format_read_header(FlipperFormat* format, char* filetype, size_t filetype_size, uint32_t* version) {
    flipper_format_rewind(format);
    return flipper_format_read_string(format, "Filetype", filetype, filetype_size) &&
           flipper_format_read_uint32(format, "Version", version);
}

bool flipper_format_read_uint32_array(FlipperFormat* format, const char* key, uint32_t* values, size_t max, size_t* count) {
    const char* start;
    size_t length;
    return find(format, key, &start, &length) && read_numbers(start, length, 10, values, max, count);
}

bool flipper_format_read_hex(FlipperFormat* format, const char* key, uint8_t* data, size_t size) {
    const char* start;
    size_t length;
    if(!find(format, key, &start, &length)) {
        return false;
    }
    size_t found = 0;
    size_t i = 0;
    while(i < length) {
        while(i < length && start[i] == ' ') {
            i++;
        }
        size_t token = i;
        while(i < length && start[i] != ' ') {
            i++;
        }
        if(i == token) {
            break;
        }
        uint32_t byte;
        if(found >= size || i - token != 2 || !parse_number(start + token, 2, 16, &byte)) {
            return false;
        }
        data[found++] = (uint8_t)byte;
    }
    return found == size;
}
