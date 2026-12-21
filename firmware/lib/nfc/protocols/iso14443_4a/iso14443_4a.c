#include "iso14443_4a.h"

#include <furi.h>
#include <string.h>

#define ISO14443_4A_PROTOCOL_NAME "ISO14443-4A"
#define ISO14443_4A_ATS_KEY "ATS"

Iso14443_4aData* iso14443_4a_alloc(void) {
    Iso14443_4aData* data = calloc(1, sizeof(Iso14443_4aData));
    data->iso14443_3a_data = iso14443_3a_alloc();
    data->ats_data.t1_tk = simple_array_alloc(&simple_array_config_uint8_t);
    return data;
}

void iso14443_4a_free(Iso14443_4aData* data) {
    if(!data) return;
    simple_array_free(data->ats_data.t1_tk);
    iso14443_3a_free(data->iso14443_3a_data);
    free(data);
}

void iso14443_4a_reset(Iso14443_4aData* data) {
    iso14443_3a_reset(data->iso14443_3a_data);
    simple_array_reset(data->ats_data.t1_tk);
    data->ats_data.tl = 0;
    data->ats_data.t0 = 0;
    data->ats_data.ta_1 = 0;
    data->ats_data.tb_1 = 0;
    data->ats_data.tc_1 = 0;
}

void iso14443_4a_copy(Iso14443_4aData* data, const Iso14443_4aData* other) {
    iso14443_3a_copy(data->iso14443_3a_data, other->iso14443_3a_data);
    data->ats_data.tl = other->ats_data.tl;
    data->ats_data.t0 = other->ats_data.t0;
    data->ats_data.ta_1 = other->ats_data.ta_1;
    data->ats_data.tb_1 = other->ats_data.tb_1;
    data->ats_data.tc_1 = other->ats_data.tc_1;
    simple_array_copy(data->ats_data.t1_tk, other->ats_data.t1_tk);
}

bool iso14443_4a_verify(Iso14443_4aData* data, const FuriString* device_type) {
    (void)data;
    return strcmp(furi_string_get_cstr(device_type), ISO14443_4A_PROTOCOL_NAME) == 0;
}

bool iso14443_4a_load(Iso14443_4aData* data, FlipperFormat* ff, uint32_t version) {
    if(!iso14443_3a_load(data->iso14443_3a_data, ff, version)) return false;
    /* The ATS is optional in the file. */
    uint8_t ats[64];
    for(size_t size = 1; size <= sizeof(ats); size++) {
        flipper_format_rewind(ff);
        if(flipper_format_read_hex(ff, ISO14443_4A_ATS_KEY, ats, size)) {
            simple_array_init(data->ats_data.t1_tk, size);
            memcpy(simple_array_get_data(data->ats_data.t1_tk), ats, size);
            data->ats_data.tl = (uint8_t)(size + 1);
            break;
        }
    }
    return true;
}

bool iso14443_4a_save(const Iso14443_4aData* data, FlipperFormat* ff) {
    if(!iso14443_3a_save(data->iso14443_3a_data, ff)) return false;
    const uint32_t count = simple_array_get_count(data->ats_data.t1_tk);
    if(count > 0) {
        if(!flipper_format_write_hex(
               ff, ISO14443_4A_ATS_KEY, simple_array_cget_data(data->ats_data.t1_tk), count))
            return false;
    }
    return true;
}

bool iso14443_4a_is_equal(const Iso14443_4aData* data, const Iso14443_4aData* other) {
    return iso14443_3a_is_equal(data->iso14443_3a_data, other->iso14443_3a_data) &&
           simple_array_is_equal(data->ats_data.t1_tk, other->ats_data.t1_tk);
}

const char* iso14443_4a_get_device_name(const Iso14443_4aData* data, NfcDeviceNameType name_type) {
    (void)data;
    (void)name_type;
    return ISO14443_4A_PROTOCOL_NAME;
}

const uint8_t* iso14443_4a_get_uid(const Iso14443_4aData* data, size_t* uid_len) {
    return iso14443_3a_get_uid(data->iso14443_3a_data, uid_len);
}

bool iso14443_4a_set_uid(Iso14443_4aData* data, const uint8_t* uid, size_t uid_len) {
    return iso14443_3a_set_uid(data->iso14443_3a_data, uid, uid_len);
}

Iso14443_3aData* iso14443_4a_get_base_data(const Iso14443_4aData* data) {
    return data->iso14443_3a_data;
}

uint16_t iso14443_4a_get_frame_size_max(const Iso14443_4aData* data) {
    /* FSCI, the low nibble of T0, maps to the maximum frame size. */
    static const uint16_t fsci_table[] = {16, 24, 32, 40, 48, 64, 96, 128, 256, 256, 256, 256, 256, 256, 256, 256};
    if(data->ats_data.tl == 0) return 0;
    return fsci_table[data->ats_data.t0 & 0x0F];
}

uint32_t iso14443_4a_get_fwt_fc_max(const Iso14443_4aData* data) {
    const uint8_t fwi = (data->ats_data.tb_1 >> 4) & 0x0F;
    return 4096U << (fwi == 0x0F ? 14 : fwi);
}

const uint8_t* iso14443_4a_get_historical_bytes(const Iso14443_4aData* data, uint32_t* count) {
    *count = simple_array_get_count(data->ats_data.t1_tk);
    return simple_array_cget_data(data->ats_data.t1_tk);
}

bool iso14443_4a_supports_bit_rate(const Iso14443_4aData* data, Iso14443_4aBitRate bit_rate) {
    (void)data;
    /* The PN532 only does 106 kbps for ISO 14443. */
    return bit_rate == Iso14443_4aBitRateBoth106Kbit;
}

bool iso14443_4a_supports_frame_option(const Iso14443_4aData* data, Iso14443_4aFrameOption option) {
    if(data->ats_data.tl == 0) return false;
    const uint8_t tc = data->ats_data.tc_1;
    if(option == Iso14443_4aFrameOptionNad) return (tc & 0x01) != 0;
    if(option == Iso14443_4aFrameOptionCid) return (tc & 0x02) != 0;
    return false;
}
