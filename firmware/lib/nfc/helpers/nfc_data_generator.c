#include "nfc_data_generator.h"

#include <nfc/protocols/mf_ultralight/mf_ultralight.h>
#include <nfc/protocols/mf_classic/mf_classic.h>

#include <furi.h>
#include <string.h>

typedef struct {
    const char* name;
    MfUltralightType mful_type;
    MfClassicType mfc_type;
    bool is_classic;
    uint8_t uid_len;
} NfcDataGeneratorConfig;

static const NfcDataGeneratorConfig generators[NfcDataGeneratorTypeNum] = {
    [NfcDataGeneratorTypeMfUltralight] = {"Mifare Ultralight", MfUltralightTypeOrigin, 0, false, 7},
    [NfcDataGeneratorTypeMfUltralightEV1_11] = {"Mifare Ultralight EV1 11", MfUltralightTypeUL11, 0, false, 7},
    [NfcDataGeneratorTypeMfUltralightEV1_H11] = {"Mifare Ultralight EV1 H11", MfUltralightTypeUL11, 0, false, 7},
    [NfcDataGeneratorTypeMfUltralightEV1_21] = {"Mifare Ultralight EV1 21", MfUltralightTypeUL21, 0, false, 7},
    [NfcDataGeneratorTypeMfUltralightEV1_H21] = {"Mifare Ultralight EV1 H21", MfUltralightTypeUL21, 0, false, 7},
    [NfcDataGeneratorTypeNTAG203] = {"NTAG203", MfUltralightTypeNTAG203, 0, false, 7},
    [NfcDataGeneratorTypeNTAG213] = {"NTAG213", MfUltralightTypeNTAG213, 0, false, 7},
    [NfcDataGeneratorTypeNTAG215] = {"NTAG215", MfUltralightTypeNTAG215, 0, false, 7},
    [NfcDataGeneratorTypeNTAG216] = {"NTAG216", MfUltralightTypeNTAG216, 0, false, 7},
    [NfcDataGeneratorTypeNTAGI2C1k] = {"NTAG I2C 1k", MfUltralightTypeNTAGI2C1K, 0, false, 7},
    [NfcDataGeneratorTypeNTAGI2C2k] = {"NTAG I2C 2k", MfUltralightTypeNTAGI2C2K, 0, false, 7},
    [NfcDataGeneratorTypeNTAGI2CPlus1k] = {"NTAG I2C Plus 1k", MfUltralightTypeNTAGI2CPlus1K, 0, false, 7},
    [NfcDataGeneratorTypeNTAGI2CPlus2k] = {"NTAG I2C Plus 2k", MfUltralightTypeNTAGI2CPlus2K, 0, false, 7},
    [NfcDataGeneratorTypeMfClassicMini] = {"Mifare Mini", 0, MfClassicTypeMini, true, 4},
    [NfcDataGeneratorTypeMfClassic1k_4b] = {"Mifare Classic 1k 4byte UID", 0, MfClassicType1k, true, 4},
    [NfcDataGeneratorTypeMfClassic1k_7b] = {"Mifare Classic 1k 7byte UID", 0, MfClassicType1k, true, 7},
    [NfcDataGeneratorTypeMfClassic4k_4b] = {"Mifare Classic 4k 4byte UID", 0, MfClassicType4k, true, 4},
    [NfcDataGeneratorTypeMfClassic4k_7b] = {"Mifare Classic 4k 7byte UID", 0, MfClassicType4k, true, 7},
};

const char* nfc_data_generator_get_name(NfcDataGeneratorType type) {
    return type < NfcDataGeneratorTypeNum ? generators[type].name : "Unknown";
}

static void nfc_generator_fill_uid(uint8_t* uid, uint8_t uid_len) {
    uid[0] = 0x04; /* NXP */
    for(uint8_t i = 1; i < uid_len; i++) uid[i] = (uint8_t)(0x10 * i + 0x05);
}

static void nfc_generator_mful(const NfcDataGeneratorConfig* config, NfcDevice* device) {
    MfUltralightData* data = mf_ultralight_alloc();
    data->type = config->mful_type;
    uint8_t uid[7];
    nfc_generator_fill_uid(uid, config->uid_len);
    iso14443_3a_set_uid(data->iso14443_3a_data, uid, config->uid_len);
    const uint8_t atqa[2] = {0x44, 0x00};
    iso14443_3a_set_atqa(data->iso14443_3a_data, atqa);
    iso14443_3a_set_sak(data->iso14443_3a_data, 0x00);
    data->pages_total = mf_ultralight_get_pages_total(config->mful_type);
    data->pages_read = data->pages_total;

    /* Pages 0-2: UID and BCC, as the card lays them out. */
    data->page[0].data[0] = uid[0];
    data->page[0].data[1] = uid[1];
    data->page[0].data[2] = uid[2];
    data->page[0].data[3] = (uint8_t)(0x88 ^ uid[0] ^ uid[1] ^ uid[2]);
    memcpy(data->page[1].data, uid + 3, 4);
    data->page[2].data[0] = (uint8_t)(uid[3] ^ uid[4] ^ uid[5] ^ uid[6]);
    /* Capability container for an NTAG. */
    if(config->mful_type >= MfUltralightTypeNTAG213) {
        data->page[3].data[0] = 0xE1;
        data->page[3].data[1] = 0x10;
        data->page[3].data[2] = 0x3E;
        data->page[3].data[3] = 0x00;
        data->page[4].data[0] = 0x03;
        data->page[4].data[2] = 0xFE;
    }
    nfc_device_set_data(device, NfcProtocolMfUltralight, data);
    mf_ultralight_free(data);
}

static void nfc_generator_mfc(const NfcDataGeneratorConfig* config, NfcDevice* device) {
    MfClassicData* data = mf_classic_alloc();
    data->type = config->mfc_type;
    uint8_t uid[7];
    nfc_generator_fill_uid(uid, config->uid_len);
    iso14443_3a_set_uid(data->iso14443_3a_data, uid, config->uid_len);
    const uint8_t atqa[2] = {(uint8_t)(config->uid_len == 7 ? 0x44 : 0x04), 0x00};
    iso14443_3a_set_atqa(data->iso14443_3a_data, atqa);
    iso14443_3a_set_sak(data->iso14443_3a_data, config->mfc_type == MfClassicType4k ? 0x18 : 0x08);

    const uint16_t blocks = mf_classic_get_total_block_num(config->mfc_type);
    /* Block 0: UID and the manufacturer bytes. */
    memcpy(data->block[0].data, uid, config->uid_len);
    for(uint16_t b = 0; b < blocks; b++) {
        data->block_read_mask[b / 32] |= (1UL << (b % 32));
    }
    const uint8_t total_sectors = mf_classic_get_total_sectors_num(config->mfc_type);
    for(uint8_t sector = 0; sector < total_sectors; sector++) {
        MfClassicSectorTrailer* trailer = mf_classic_get_sector_trailer_by_sector(data, sector);
        memset(trailer->key_a.data, 0xFF, 6);
        memset(trailer->key_b.data, 0xFF, 6);
        trailer->access_bits.data[0] = 0xFF;
        trailer->access_bits.data[1] = 0x07;
        trailer->access_bits.data[2] = 0x80;
        trailer->access_bits.data[3] = 0x69;
        mf_classic_set_key_found(data, sector, MfClassicKeyTypeA, 0xFFFFFFFFFFFFULL);
        mf_classic_set_key_found(data, sector, MfClassicKeyTypeB, 0xFFFFFFFFFFFFULL);
    }
    nfc_device_set_data(device, NfcProtocolMfClassic, data);
    mf_classic_free(data);
}

void nfc_data_generator_fill_data(NfcDataGeneratorType type, NfcDevice* nfc_device) {
    furi_check(type < NfcDataGeneratorTypeNum);
    const NfcDataGeneratorConfig* config = &generators[type];
    if(config->is_classic) {
        nfc_generator_mfc(config, nfc_device);
    } else {
        nfc_generator_mful(config, nfc_device);
    }
}
