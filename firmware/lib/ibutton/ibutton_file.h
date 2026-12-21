#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <flipper_format/flipper_format.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Flipper's .ibtn file, around a protocol's own data:
 *   Filetype: Flipper iButton key
 *   Version: 2
 *   Protocol: DS1990
 *   Rom Data: 01 DE AD BE EF 00 00 29
 * Format 1 files say "Key type: Dallas" (or Cyfral, Metakom) and "Data". */

#define IBUTTON_FILE_TYPE "Flipper iButton key"
#define IBUTTON_CURRENT_FORMAT_VERSION 2U
#define IBUTTON_PROTOCOL_KEY_V1 "Key type"
#define IBUTTON_PROTOCOL_KEY_V2 "Protocol"

/** The header and "Protocol: <name>"; the protocol's data follows. */
bool ibutton_file_write_header(FlipperFormat* ff, const char* protocol_name);
/**
 * Read the header and the protocol name as the file spells it (format 1:
 * "Key type", format 2: "Protocol"). Returns the format version, 0 if the
 * file is not an iButton key of a known version.
 */
uint32_t ibutton_file_read_header(FlipperFormat* ff, char* protocol_name, size_t protocol_name_size);

#ifdef __cplusplus
}
#endif
