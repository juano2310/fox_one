#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * The Flipper File Format: text files of "Key: value" lines, as used by .sub,
 * .ir and .rfid files, so keys saved here open on a Flipper and the other way
 * round. The whole file is held in memory (FLIPPER_FORMAT_MAX_SIZE at most).
 *
 * Reads search forward from the last key read, as in flipperzero-firmware, so
 * a file with repeated keys (the buttons of a remote) is read in order.
 */
#define FLIPPER_FORMAT_MAX_SIZE (48 * 1024)

typedef struct FlipperFormat FlipperFormat;

FlipperFormat* flipper_format_alloc(void);
void flipper_format_free(FlipperFormat* format);

/** Replace the content with a file's. False if it is missing or too large. */
bool flipper_format_load(FlipperFormat* format, const char* path);
/** Write the content to a file, replacing it. */
bool flipper_format_save(const FlipperFormat* format, const char* path);

void flipper_format_set_text(FlipperFormat* format, const char* text);
const char* flipper_format_get_text(const FlipperFormat* format);
/** Start reading from the top again. */
void flipper_format_rewind(FlipperFormat* format);

bool flipper_format_write_header(FlipperFormat* format, const char* filetype, uint32_t version);
bool flipper_format_write_comment(FlipperFormat* format, const char* text);
bool flipper_format_write_string(FlipperFormat* format, const char* key, const char* value);
bool flipper_format_write_uint32(FlipperFormat* format, const char* key, uint32_t value);
bool flipper_format_write_hex(FlipperFormat* format, const char* key, const uint8_t* data, size_t size);
bool flipper_format_write_uint32_array(FlipperFormat* format, const char* key, const uint32_t* values, size_t count);

bool flipper_format_read_header(FlipperFormat* format, char* filetype, size_t filetype_size, uint32_t* version);
bool flipper_format_read_string(FlipperFormat* format, const char* key, char* value, size_t value_size);
bool flipper_format_read_uint32(FlipperFormat* format, const char* key, uint32_t* value);
/** Exactly `size` bytes must be present. */
bool flipper_format_read_hex(FlipperFormat* format, const char* key, uint8_t* data, size_t size);
/** Up to `max` values; false if there are more or none. */
bool flipper_format_read_uint32_array(FlipperFormat* format, const char* key, uint32_t* values, size_t max, size_t* count);

#ifdef __cplusplus
}
#endif
