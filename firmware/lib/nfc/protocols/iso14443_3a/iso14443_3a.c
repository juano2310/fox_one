#include "iso14443_3a.h"

#include <furi.h>
#include <nfc/nfc_common.h>

#include <stdlib.h>
#include <string.h>

#define ISO14443_3A_PROTOCOL_NAME "ISO14443-3A"
#define ISO14443_3A_ATQA_KEY "ATQA"
#define ISO14443_3A_SAK_KEY "SAK"
#define ISO14443_3A_UID_KEY "UID"

Iso14443_3aData* iso14443_3a_alloc(void) {
    return calloc(1, sizeof(Iso14443_3aData));
}

void iso14443_3a_free(Iso14443_3aData* data) {
    free(data);
}

void iso14443_3a_reset(Iso14443_3aData* data) {
    memset(data, 0, sizeof(Iso14443_3aData));
}

void iso14443_3a_copy(Iso14443_3aData* data, const Iso14443_3aData* other) {
    *data = *other;
}

bool iso14443_3a_verify(Iso14443_3aData* data, const FuriString* device_type) {
    (void)data;
    return strcmp(furi_string_get_cstr(device_type), ISO14443_3A_PROTOCOL_NAME) == 0;
}

bool iso14443_3a_load(Iso14443_3aData* data, FlipperFormat* ff, uint32_t version) {
    bool parsed = false;
    do {
        /* UID is written by the shared header (nfc_device), so only ATQA and SAK here. */
        if(!flipper_format_read_hex(ff, ISO14443_3A_ATQA_KEY, data->atqa, 2)) break;
        if(!flipper_format_read_hex(ff, ISO14443_3A_SAK_KEY, &data->sak, 1)) break;
        if(version > NFC_LSB_ATQA_FORMAT_VERSION) {
            const uint8_t tmp = data->atqa[0];
            data->atqa[0] = data->atqa[1];
            data->atqa[1] = tmp;
        }
        parsed = true;
    } while(false);
    return parsed;
}

bool iso14443_3a_save(const Iso14443_3aData* data, FlipperFormat* ff) {
    bool saved = false;
    do {
        /* Saved MSB-first, as Flipper does for companion apps. */
        const uint8_t atqa[2] = {data->atqa[1], data->atqa[0]};
        if(!flipper_format_write_comment(ff, ISO14443_3A_PROTOCOL_NAME " specific data")) break;
        if(!flipper_format_write_hex(ff, ISO14443_3A_ATQA_KEY, atqa, 2)) break;
        if(!flipper_format_write_hex(ff, ISO14443_3A_SAK_KEY, &data->sak, 1)) break;
        saved = true;
    } while(false);
    return saved;
}

bool iso14443_3a_is_equal(const Iso14443_3aData* data, const Iso14443_3aData* other) {
    return memcmp(data, other, sizeof(Iso14443_3aData)) == 0;
}

const char* iso14443_3a_get_device_name(const Iso14443_3aData* data, NfcDeviceNameType name_type) {
    (void)data;
    (void)name_type;
    return ISO14443_3A_PROTOCOL_NAME;
}

const uint8_t* iso14443_3a_get_uid(const Iso14443_3aData* data, size_t* uid_len) {
    if(uid_len) *uid_len = data->uid_len;
    return data->uid;
}

bool iso14443_3a_set_uid(Iso14443_3aData* data, const uint8_t* uid, size_t uid_len) {
    const bool valid = uid_len == ISO14443_3A_UID_4_BYTES || uid_len == ISO14443_3A_UID_7_BYTES ||
                       uid_len == ISO14443_3A_UID_10_BYTES;
    if(valid) {
        memcpy(data->uid, uid, uid_len);
        data->uid_len = (uint8_t)uid_len;
    }
    return valid;
}

Iso14443_3aData* iso14443_3a_get_base_data(const Iso14443_3aData* data) {
    furi_crash("iso14443_3a has no base data");
    (void)data;
    return NULL;
}

uint32_t iso14443_3a_get_cuid(const Iso14443_3aData* data) {
    /* Last four bytes of the UID, as the card uses them for Crypto1. */
    const uint8_t* uid = data->uid;
    const size_t offset = data->uid_len > 4 ? data->uid_len - 4 : 0;
    return ((uint32_t)uid[offset] << 24) | ((uint32_t)uid[offset + 1] << 16) |
           ((uint32_t)uid[offset + 2] << 8) | uid[offset + 3];
}

bool iso14443_3a_supports_iso14443_4(const Iso14443_3aData* data) {
    return (data->sak & 0x20) != 0;
}

uint8_t iso14443_3a_get_sak(const Iso14443_3aData* data) {
    return data->sak;
}

void iso14443_3a_get_atqa(const Iso14443_3aData* data, uint8_t atqa[2]) {
    memcpy(atqa, data->atqa, sizeof(data->atqa));
}

void iso14443_3a_set_sak(Iso14443_3aData* data, uint8_t sak) {
    data->sak = sak;
}

void iso14443_3a_set_atqa(Iso14443_3aData* data, const uint8_t atqa[2]) {
    memcpy(data->atqa, atqa, sizeof(data->atqa));
}
