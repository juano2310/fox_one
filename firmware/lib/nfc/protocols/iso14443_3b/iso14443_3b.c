#include "iso14443_3b.h"

#include <furi.h>
#include <stdlib.h>
#include <string.h>

#define ISO14443_3B_PROTOCOL_NAME "ISO14443-3B"

struct Iso14443_3bData {
    uint8_t pupi[ISO14443_3B_UID_SIZE];
    uint8_t application_data[ISO14443_3B_APP_DATA_SIZE];
    uint8_t protocol_info[ISO14443_3B_PROTOCOL_INFO_SIZE];
};

Iso14443_3bData* iso14443_3b_alloc(void) {
    return calloc(1, sizeof(Iso14443_3bData));
}

void iso14443_3b_free(Iso14443_3bData* data) {
    free(data);
}

void iso14443_3b_reset(Iso14443_3bData* data) {
    memset(data, 0, sizeof(Iso14443_3bData));
}

void iso14443_3b_copy(Iso14443_3bData* data, const Iso14443_3bData* other) {
    *data = *other;
}

bool iso14443_3b_verify(Iso14443_3bData* data, const FuriString* device_type) {
    (void)data;
    return strcmp(furi_string_get_cstr(device_type), ISO14443_3B_PROTOCOL_NAME) == 0;
}

bool iso14443_3b_load(Iso14443_3bData* data, FlipperFormat* ff, uint32_t version) {
    (void)version;
    bool parsed = false;
    do {
        if(!flipper_format_read_hex(ff, "PUPI", data->pupi, ISO14443_3B_UID_SIZE)) break;
        if(!flipper_format_read_hex(
               ff, "Application data", data->application_data, ISO14443_3B_APP_DATA_SIZE))
            break;
        if(!flipper_format_read_hex(
               ff, "Protocol info", data->protocol_info, ISO14443_3B_PROTOCOL_INFO_SIZE))
            break;
        parsed = true;
    } while(false);
    return parsed;
}

bool iso14443_3b_save(const Iso14443_3bData* data, FlipperFormat* ff) {
    bool saved = false;
    do {
        if(!flipper_format_write_comment(ff, ISO14443_3B_PROTOCOL_NAME " specific data")) break;
        if(!flipper_format_write_hex(ff, "PUPI", data->pupi, ISO14443_3B_UID_SIZE)) break;
        if(!flipper_format_write_hex(
               ff, "Application data", data->application_data, ISO14443_3B_APP_DATA_SIZE))
            break;
        if(!flipper_format_write_hex(
               ff, "Protocol info", data->protocol_info, ISO14443_3B_PROTOCOL_INFO_SIZE))
            break;
        saved = true;
    } while(false);
    return saved;
}

bool iso14443_3b_is_equal(const Iso14443_3bData* data, const Iso14443_3bData* other) {
    return memcmp(data, other, sizeof(Iso14443_3bData)) == 0;
}

const char* iso14443_3b_get_device_name(const Iso14443_3bData* data, NfcDeviceNameType name_type) {
    (void)data;
    (void)name_type;
    return ISO14443_3B_PROTOCOL_NAME;
}

const uint8_t* iso14443_3b_get_uid(const Iso14443_3bData* data, size_t* uid_len) {
    if(uid_len) *uid_len = ISO14443_3B_UID_SIZE;
    return data->pupi;
}

bool iso14443_3b_set_uid(Iso14443_3bData* data, const uint8_t* uid, size_t uid_len) {
    if(uid_len != ISO14443_3B_UID_SIZE) return false;
    memcpy(data->pupi, uid, uid_len);
    return true;
}

Iso14443_3bData* iso14443_3b_get_base_data(const Iso14443_3bData* data) {
    (void)data;
    furi_crash("iso14443_3b has no base data");
    return NULL;
}

bool iso14443_3b_supports_iso14443_4(const Iso14443_3bData* data) {
    return (data->protocol_info[1] & 0x01) != 0;
}

bool iso14443_3b_supports_bit_rate(const Iso14443_3bData* data, Iso14443_3bBitRate bit_rate) {
    (void)data;
    return bit_rate == Iso14443_3bBitRateBoth106Kbit;
}

bool iso14443_3b_supports_frame_option(const Iso14443_3bData* data, Iso14443_3bFrameOption option) {
    const uint8_t protocol_type = data->protocol_info[1];
    if(option == Iso14443_3bFrameOptionNad) return (protocol_type & 0x02) != 0;
    if(option == Iso14443_3bFrameOptionCid) return (protocol_type & 0x01) != 0;
    return false;
}

const uint8_t* iso14443_3b_get_application_data(const Iso14443_3bData* data, size_t* data_size) {
    if(data_size) *data_size = ISO14443_3B_APP_DATA_SIZE;
    return data->application_data;
}

uint16_t iso14443_3b_get_frame_size_max(const Iso14443_3bData* data) {
    static const uint16_t table[] = {16, 24, 32, 40, 48, 64, 96, 128, 256, 256, 256, 256, 256, 256, 256, 256};
    return table[(data->protocol_info[1] >> 4) & 0x0F];
}

uint32_t iso14443_3b_get_fwt_fc_max(const Iso14443_3bData* data) {
    const uint8_t fwi = (data->protocol_info[2] >> 4) & 0x0F;
    return 4096U << (fwi == 0x0F ? 14 : fwi);
}

void iso14443_3b_set_atqb(Iso14443_3bData* data, const uint8_t atqb[12]) {
    /* ATQB: 50, PUPI (4), application data (4), protocol info (3). */
    memcpy(data->pupi, atqb + 1, ISO14443_3B_UID_SIZE);
    memcpy(data->application_data, atqb + 5, ISO14443_3B_APP_DATA_SIZE);
    memcpy(data->protocol_info, atqb + 9, ISO14443_3B_PROTOCOL_INFO_SIZE);
}
