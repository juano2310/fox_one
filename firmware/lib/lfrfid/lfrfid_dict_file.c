#include "lfrfid_dict_file.h"

#include <stdlib.h>
#include <string.h>

#include <flipper_format/flipper_format.h>

#define LFRFID_DICT_FILETYPE "Flipper RFID key"

bool lfrfid_dict_file_save(ProtocolDict* dict, ProtocolId protocol, const char* filename) {
    if(!dict || protocol == PROTOCOL_NO || !filename) {
        return false;
    }
    const size_t data_size = protocol_dict_get_data_size(dict, (size_t)protocol);
    uint8_t* data = malloc(data_size ? data_size : 1);
    FlipperFormat* file = flipper_format_alloc();
    bool ok = data && file;
    if(ok) {
        protocol_dict_get_data(dict, (size_t)protocol, data, data_size);
        ok = flipper_format_write_header(file, LFRFID_DICT_FILETYPE, 1) &&
             flipper_format_write_string(file, "Key type", protocol_dict_get_name(dict, (size_t)protocol)) &&
             flipper_format_write_hex(file, "Data", data, data_size) && flipper_format_save(file, filename);
    }
    if(file) {
        flipper_format_free(file);
    }
    free(data);
    return ok;
}

ProtocolId lfrfid_dict_file_load(ProtocolDict* dict, const char* filename) {
    if(!dict || !filename) {
        return PROTOCOL_NO;
    }
    ProtocolId result = PROTOCOL_NO;
    const size_t max_size = protocol_dict_get_max_data_size(dict);
    uint8_t* data = malloc(max_size ? max_size : 1);
    FlipperFormat* file = flipper_format_alloc();
    char text[40];
    uint32_t version = 0;
    if(data && file && flipper_format_load(file, filename) &&
       flipper_format_read_header(file, text, sizeof(text), &version) && strcmp(text, LFRFID_DICT_FILETYPE) == 0 &&
       version == 1 && flipper_format_read_string(file, "Key type", text, sizeof(text))) {
        const ProtocolId protocol = protocol_dict_get_protocol_by_name(dict, text);
        if(protocol != PROTOCOL_NO) {
            const size_t data_size = protocol_dict_get_data_size(dict, (size_t)protocol);
            if(flipper_format_read_hex(file, "Data", data, data_size)) {
                protocol_dict_set_data(dict, (size_t)protocol, data, data_size);
                result = protocol;
            }
        }
    }
    if(file) {
        flipper_format_free(file);
    }
    free(data);
    return result;
}
