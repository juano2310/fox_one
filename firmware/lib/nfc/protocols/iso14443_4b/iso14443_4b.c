#include "iso14443_4b.h"

#include <furi.h>
#include <stdlib.h>
#include <string.h>

#define ISO14443_4B_PROTOCOL_NAME "ISO14443-4B"

struct Iso14443_4bData {
    Iso14443_3bData* iso14443_3b_data;
};

Iso14443_4bData* iso14443_4b_alloc(void) {
    Iso14443_4bData* data = calloc(1, sizeof(Iso14443_4bData));
    data->iso14443_3b_data = iso14443_3b_alloc();
    return data;
}

void iso14443_4b_free(Iso14443_4bData* data) {
    if(!data) return;
    iso14443_3b_free(data->iso14443_3b_data);
    free(data);
}

void iso14443_4b_reset(Iso14443_4bData* data) {
    iso14443_3b_reset(data->iso14443_3b_data);
}

void iso14443_4b_copy(Iso14443_4bData* data, const Iso14443_4bData* other) {
    iso14443_3b_copy(data->iso14443_3b_data, other->iso14443_3b_data);
}

bool iso14443_4b_verify(Iso14443_4bData* data, const FuriString* device_type) {
    (void)data;
    return strcmp(furi_string_get_cstr(device_type), ISO14443_4B_PROTOCOL_NAME) == 0;
}

bool iso14443_4b_load(Iso14443_4bData* data, FlipperFormat* ff, uint32_t version) {
    return iso14443_3b_load(data->iso14443_3b_data, ff, version);
}

bool iso14443_4b_save(const Iso14443_4bData* data, FlipperFormat* ff) {
    return iso14443_3b_save(data->iso14443_3b_data, ff);
}

bool iso14443_4b_is_equal(const Iso14443_4bData* data, const Iso14443_4bData* other) {
    return iso14443_3b_is_equal(data->iso14443_3b_data, other->iso14443_3b_data);
}

const char* iso14443_4b_get_device_name(const Iso14443_4bData* data, NfcDeviceNameType name_type) {
    (void)data;
    (void)name_type;
    return ISO14443_4B_PROTOCOL_NAME;
}

const uint8_t* iso14443_4b_get_uid(const Iso14443_4bData* data, size_t* uid_len) {
    return iso14443_3b_get_uid(data->iso14443_3b_data, uid_len);
}

bool iso14443_4b_set_uid(Iso14443_4bData* data, const uint8_t* uid, size_t uid_len) {
    return iso14443_3b_set_uid(data->iso14443_3b_data, uid, uid_len);
}

Iso14443_3bData* iso14443_4b_get_base_data(const Iso14443_4bData* data) {
    return data->iso14443_3b_data;
}
