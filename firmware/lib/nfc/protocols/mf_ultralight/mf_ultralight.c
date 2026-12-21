#include "mf_ultralight.h"

#include <furi.h>
#include <nfc/nfc_common.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    const char* full_name;
    const char* type_name;
    uint16_t pages_total;
    uint16_t config_page;
    uint32_t feature_set;
} MfUltralightFeatures;

#define MFUL_COMMON                                                                            \
    (MfUltralightFeatureSupportReadVersion | MfUltralightFeatureSupportReadSignature |         \
     MfUltralightFeatureSupportReadCounter | MfUltralightFeatureSupportFastRead |              \
     MfUltralightFeatureSupportPasswordAuth | MfUltralightFeatureSupportDynamicLock)

static const MfUltralightFeatures mf_ultralight_features[MfUltralightTypeNum] = {
    [MfUltralightTypeOrigin] =
        {"Mifare Ultralight", "MF0ICU1", 16, 0, MfUltralightFeatureSupportCompatibleWrite},
    [MfUltralightTypeNTAG203] =
        {"NTAG203", "NTAG203", 42, 0, MfUltralightFeatureSupportCounterInMemory},
    [MfUltralightTypeMfulC] =
        {"Mifare Ultralight C",
         "MF0ICU2",
         48,
         0,
         MfUltralightFeatureSupportCompatibleWrite | MfUltralightFeatureSupportAuthenticate},
    [MfUltralightTypeUL11] =
        {"Mifare Ultralight 11", "MF0UL11", 20, 16, MFUL_COMMON | MfUltralightFeatureSupportCheckTearingFlag},
    [MfUltralightTypeUL21] =
        {"Mifare Ultralight 21", "MF0UL21", 41, 37, MFUL_COMMON | MfUltralightFeatureSupportCheckTearingFlag},
    [MfUltralightTypeNTAG213] = {"NTAG213", "NTAG213", 45, 41, MFUL_COMMON | MfUltralightFeatureSupportAsciiMirror},
    [MfUltralightTypeNTAG215] = {"NTAG215", "NTAG215", 135, 131, MFUL_COMMON | MfUltralightFeatureSupportAsciiMirror},
    [MfUltralightTypeNTAG216] = {"NTAG216", "NTAG216", 231, 227, MFUL_COMMON | MfUltralightFeatureSupportAsciiMirror},
    [MfUltralightTypeNTAGI2C1K] = {"NTAG I2C 1K", "NT3H1101", 231, 227, MFUL_COMMON | MfUltralightFeatureSupportSectorSelect},
    [MfUltralightTypeNTAGI2C2K] = {"NTAG I2C 2K", "NT3H1201", 485, 0, MFUL_COMMON | MfUltralightFeatureSupportSectorSelect},
    [MfUltralightTypeNTAGI2CPlus1K] = {"NTAG I2C Plus 1K", "NT3H2111", 236, 227, MFUL_COMMON | MfUltralightFeatureSupportSectorSelect},
    [MfUltralightTypeNTAGI2CPlus2K] = {"NTAG I2C Plus 2K", "NT3H2211", 492, 227, MFUL_COMMON | MfUltralightFeatureSupportSectorSelect},
};

MfUltralightData* mf_ultralight_alloc(void) {
    MfUltralightData* data = calloc(1, sizeof(MfUltralightData));
    data->iso14443_3a_data = iso14443_3a_alloc();
    data->type = MfUltralightTypeOrigin;
    return data;
}

void mf_ultralight_free(MfUltralightData* data) {
    if(!data) return;
    iso14443_3a_free(data->iso14443_3a_data);
    free(data);
}

void mf_ultralight_reset(MfUltralightData* data) {
    iso14443_3a_reset(data->iso14443_3a_data);
    Iso14443_3aData* iso = data->iso14443_3a_data;
    memset((uint8_t*)data + sizeof(Iso14443_3aData*), 0, sizeof(MfUltralightData) - sizeof(Iso14443_3aData*));
    data->iso14443_3a_data = iso;
}

void mf_ultralight_copy(MfUltralightData* data, const MfUltralightData* other) {
    Iso14443_3aData* iso = data->iso14443_3a_data;
    *data = *other;
    data->iso14443_3a_data = iso;
    iso14443_3a_copy(data->iso14443_3a_data, other->iso14443_3a_data);
}

bool mf_ultralight_verify(MfUltralightData* data, const FuriString* device_type) {
    (void)data;
    const char* type = furi_string_get_cstr(device_type);
    for(MfUltralightType i = 0; i < MfUltralightTypeNum; i++) {
        if(strcmp(type, mf_ultralight_features[i].full_name) == 0) return true;
    }
    return strcmp(type, "UID") == 0;
}

bool mf_ultralight_load(MfUltralightData* data, FlipperFormat* ff, uint32_t version) {
    bool parsed = false;
    do {
        if(!iso14443_3a_load(data->iso14443_3a_data, ff, version)) break;
        uint32_t data_format_version = 0;
        if(!flipper_format_read_uint32(ff, "Data format version", &data_format_version)) {
            flipper_format_rewind(ff);
        }
        char type_name[32] = {0};
        if(!flipper_format_read_string(ff, "Mifare Ultralight type", type_name, sizeof(type_name))) break;
        for(MfUltralightType i = 0; i < MfUltralightTypeNum; i++) {
            if(strcmp(type_name, mf_ultralight_features[i].type_name) == 0) {
                data->type = i;
                break;
            }
        }
        uint32_t pages_total = 0;
        uint32_t pages_read = 0;
        if(!flipper_format_read_uint32(ff, "Pages total", &pages_total)) break;
        if(!flipper_format_read_uint32(ff, "Pages read", &pages_read)) break;
        if(pages_total > MF_ULTRALIGHT_MAX_PAGE_NUM) break;
        data->pages_total = (uint16_t)pages_total;
        data->pages_read = (uint16_t)pages_read;
        bool pages_parsed = true;
        for(uint32_t i = 0; i < pages_total; i++) {
            char key[16];
            snprintf(key, sizeof(key), "Page %lu", (unsigned long)i);
            if(!flipper_format_read_hex(ff, key, data->page[i].data, MF_ULTRALIGHT_PAGE_SIZE)) {
                pages_parsed = false;
                break;
            }
        }
        if(!pages_parsed) break;
        /* Signature, counters and version are optional. */
        flipper_format_read_hex(ff, "Signature", data->signature.data, MF_ULTRALIGHT_SIGNATURE_SIZE);
        parsed = true;
    } while(false);
    return parsed;
}

bool mf_ultralight_save(const MfUltralightData* data, FlipperFormat* ff) {
    bool saved = false;
    do {
        if(!iso14443_3a_save(data->iso14443_3a_data, ff)) break;
        if(!flipper_format_write_comment(ff, "Mifare Ultralight specific data")) break;
        if(!flipper_format_write_string(
               ff, "Mifare Ultralight type", mf_ultralight_features[data->type].type_name))
            break;
        if(!flipper_format_write_uint32(ff, "Signature size", MF_ULTRALIGHT_SIGNATURE_SIZE)) break;
        if(!flipper_format_write_hex(ff, "Signature", data->signature.data, MF_ULTRALIGHT_SIGNATURE_SIZE))
            break;
        if(!flipper_format_write_uint32(ff, "Pages total", data->pages_total)) break;
        if(!flipper_format_write_uint32(ff, "Pages read", data->pages_read)) break;
        bool pages_saved = true;
        for(uint16_t i = 0; i < data->pages_total; i++) {
            char key[16];
            snprintf(key, sizeof(key), "Page %u", i);
            if(!flipper_format_write_hex(ff, key, data->page[i].data, MF_ULTRALIGHT_PAGE_SIZE)) {
                pages_saved = false;
                break;
            }
        }
        if(!pages_saved) break;
        saved = true;
    } while(false);
    return saved;
}

bool mf_ultralight_is_equal(const MfUltralightData* data, const MfUltralightData* other) {
    return iso14443_3a_is_equal(data->iso14443_3a_data, other->iso14443_3a_data) &&
           data->type == other->type && data->pages_total == other->pages_total &&
           memcmp(data->page, other->page, sizeof(MfUltralightPage) * data->pages_total) == 0;
}

const char* mf_ultralight_get_device_name(const MfUltralightData* data, NfcDeviceNameType name_type) {
    (void)name_type;
    return mf_ultralight_features[data->type].full_name;
}

const uint8_t* mf_ultralight_get_uid(const MfUltralightData* data, size_t* uid_len) {
    return iso14443_3a_get_uid(data->iso14443_3a_data, uid_len);
}

bool mf_ultralight_set_uid(MfUltralightData* data, const uint8_t* uid, size_t uid_len) {
    return iso14443_3a_set_uid(data->iso14443_3a_data, uid, uid_len);
}

Iso14443_3aData* mf_ultralight_get_base_data(const MfUltralightData* data) {
    return data->iso14443_3a_data;
}

MfUltralightType mf_ultralight_get_type_by_version(MfUltralightVersion* version) {
    if(version->storage_size == 0x0B) return MfUltralightTypeUL11;
    if(version->storage_size == 0x0E) return MfUltralightTypeUL21;
    if(version->prod_subtype == 0x02 && version->prod_ver_major == 0x01) {
        /* NTAG21x by storage size */
        switch(version->storage_size) {
        case 0x0F:
            return MfUltralightTypeNTAG213;
        case 0x11:
            return MfUltralightTypeNTAG215;
        case 0x13:
            return MfUltralightTypeNTAG216;
        default:
            break;
        }
    }
    if(version->prod_subtype == 0x05) {
        switch(version->storage_size) {
        case 0x13:
            return MfUltralightTypeNTAGI2C1K;
        case 0x15:
            return MfUltralightTypeNTAGI2C2K;
        default:
            break;
        }
    }
    return MfUltralightTypeOrigin;
}

uint16_t mf_ultralight_get_pages_total(MfUltralightType type) {
    return type < MfUltralightTypeNum ? mf_ultralight_features[type].pages_total : 0;
}

uint32_t mf_ultralight_get_feature_support_set(MfUltralightType type) {
    return type < MfUltralightTypeNum ? mf_ultralight_features[type].feature_set : 0;
}

uint16_t mf_ultralight_get_config_page_num(MfUltralightType type) {
    return type < MfUltralightTypeNum ? mf_ultralight_features[type].config_page : 0;
}

uint8_t mf_ultralight_get_write_end_page(MfUltralightType type) {
    const uint16_t total = mf_ultralight_get_pages_total(type);
    return (uint8_t)(total > 255 ? 255 : total);
}

uint8_t mf_ultralight_get_pwd_page_num(MfUltralightType type) {
    const uint16_t config = mf_ultralight_get_config_page_num(type);
    return config ? (uint8_t)(config + 2) : 0;
}

bool mf_ultralight_is_page_pwd_or_pack(MfUltralightType type, uint16_t page_num) {
    const uint8_t pwd = mf_ultralight_get_pwd_page_num(type);
    return pwd && (page_num == pwd || page_num == pwd + 1);
}

bool mf_ultralight_support_feature(const uint32_t feature_set, const uint32_t features_to_check) {
    return (feature_set & features_to_check) != 0;
}

bool mf_ultralight_get_config_page(const MfUltralightData* data, MfUltralightConfigPages** config) {
    const uint16_t config_page = mf_ultralight_get_config_page_num(data->type);
    if(config_page == 0) return false;
    *config = (MfUltralightConfigPages*)&data->page[config_page];
    return true;
}

bool mf_ultralight_is_all_data_read(const MfUltralightData* data) {
    return data->pages_read == data->pages_total && data->pages_total > 0;
}

bool mf_ultralight_detect_protocol(const Iso14443_3aData* iso14443_3a_data) {
    uint8_t atqa[2];
    iso14443_3a_get_atqa(iso14443_3a_data, atqa);
    const uint8_t sak = iso14443_3a_get_sak(iso14443_3a_data);
    return atqa[0] == 0x44 && atqa[1] == 0x00 && sak == 0x00;
}

bool mf_ultralight_is_counter_configured(const MfUltralightData* data) {
    MfUltralightConfigPages* config;
    if(!mf_ultralight_get_config_page(data, &config)) return false;
    return config->access.nfc_cnt_en;
}
