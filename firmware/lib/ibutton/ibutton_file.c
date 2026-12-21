#include "ibutton_file.h"

#include <string.h>

bool ibutton_file_write_header(FlipperFormat* ff, const char* protocol_name) {
    return flipper_format_write_header(ff, IBUTTON_FILE_TYPE, IBUTTON_CURRENT_FORMAT_VERSION) &&
           flipper_format_write_string(ff, IBUTTON_PROTOCOL_KEY_V2, protocol_name);
}

uint32_t ibutton_file_read_header(FlipperFormat* ff, char* protocol_name, size_t protocol_name_size) {
    char filetype[32];
    uint32_t version = 0;
    if(!flipper_format_read_header(ff, filetype, sizeof(filetype), &version) ||
       strcmp(filetype, IBUTTON_FILE_TYPE) != 0) {
        return 0;
    }
    const char* key = version == 1 ? IBUTTON_PROTOCOL_KEY_V1 : version == 2 ? IBUTTON_PROTOCOL_KEY_V2 : NULL;
    if(!key || !flipper_format_read_string(ff, key, protocol_name, protocol_name_size)) {
        return 0;
    }
    return version;
}
