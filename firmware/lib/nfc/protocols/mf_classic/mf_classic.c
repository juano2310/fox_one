#include "mf_classic.h"

#include <furi.h>
#include <nfc/nfc_common.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

uint8_t mf_classic_get_total_sectors_num(MfClassicType type) {
    switch(type) {
    case MfClassicTypeMini:
        return 5;
    case MfClassicType1k:
        return 16;
    case MfClassicType4k:
        return 40;
    default:
        return 0;
    }
}

uint16_t mf_classic_get_total_block_num(MfClassicType type) {
    switch(type) {
    case MfClassicTypeMini:
        return 20;
    case MfClassicType1k:
        return 64;
    case MfClassicType4k:
        return 256;
    default:
        return 0;
    }
}

uint8_t mf_classic_get_blocks_num_in_sector(uint8_t sector) {
    return sector < 32 ? 4 : 16;
}

uint8_t mf_classic_get_first_block_num_of_sector(uint8_t sector) {
    if(sector < 32) {
        return sector * 4;
    }
    return 32 * 4 + (sector - 32) * 16;
}

uint8_t mf_classic_get_sector_by_block(uint8_t block) {
    if(block < 128) {
        return block / 4;
    }
    return 32 + (block - 128) / 16;
}

uint8_t mf_classic_get_sector_trailer_num_by_sector(uint8_t sector) {
    return mf_classic_get_first_block_num_of_sector(sector) +
           mf_classic_get_blocks_num_in_sector(sector) - 1;
}

uint8_t mf_classic_get_sector_trailer_num_by_block(uint8_t block) {
    return mf_classic_get_sector_trailer_num_by_sector(mf_classic_get_sector_by_block(block));
}

bool mf_classic_is_sector_trailer(uint8_t block) {
    return block == mf_classic_get_sector_trailer_num_by_block(block);
}

MfClassicSectorTrailer*
    mf_classic_get_sector_trailer_by_sector(const MfClassicData* data, uint8_t sector_num) {
    const uint8_t block = mf_classic_get_sector_trailer_num_by_sector(sector_num);
    return (MfClassicSectorTrailer*)&data->block[block];
}

void mf_classic_set_sector_trailer_read(
    MfClassicData* data,
    uint8_t block_num,
    MfClassicSectorTrailer* sec_tr) {
    data->block[block_num].data[0] = 0; /* mark present */
    memcpy(&data->block[block_num], sec_tr, sizeof(MfClassicBlock));
    const uint32_t bit = block_num;
    data->block_read_mask[bit / 32] |= (1UL << (bit % 32));
}

MfClassicData* mf_classic_alloc(void) {
    MfClassicData* data = calloc(1, sizeof(MfClassicData));
    data->iso14443_3a_data = iso14443_3a_alloc();
    data->type = MfClassicType1k;
    return data;
}

void mf_classic_free(MfClassicData* data) {
    if(!data) return;
    iso14443_3a_free(data->iso14443_3a_data);
    free(data);
}

void mf_classic_reset(MfClassicData* data) {
    iso14443_3a_reset(data->iso14443_3a_data);
    Iso14443_3aData* iso = data->iso14443_3a_data;
    memset((uint8_t*)data + sizeof(Iso14443_3aData*), 0, sizeof(MfClassicData) - sizeof(Iso14443_3aData*));
    data->iso14443_3a_data = iso;
}

void mf_classic_copy(MfClassicData* data, const MfClassicData* other) {
    Iso14443_3aData* iso = data->iso14443_3a_data;
    *data = *other;
    data->iso14443_3a_data = iso;
    iso14443_3a_copy(data->iso14443_3a_data, other->iso14443_3a_data);
}

bool mf_classic_verify(MfClassicData* data, const FuriString* device_type) {
    (void)data;
    return strcmp(furi_string_get_cstr(device_type), "Mifare Classic") == 0;
}

static const char* mf_classic_type_name(MfClassicType type) {
    switch(type) {
    case MfClassicTypeMini:
        return "MINI";
    case MfClassicType4k:
        return "4K";
    default:
        return "1K";
    }
}

bool mf_classic_load(MfClassicData* data, FlipperFormat* ff, uint32_t version) {
    bool parsed = false;
    do {
        if(!iso14443_3a_load(data->iso14443_3a_data, ff, version)) break;
        char type_name[16] = {0};
        if(!flipper_format_read_string(ff, "Mifare Classic type", type_name, sizeof(type_name))) break;
        if(strcmp(type_name, "MINI") == 0) {
            data->type = MfClassicTypeMini;
        } else if(strcmp(type_name, "4K") == 0) {
            data->type = MfClassicType4k;
        } else {
            data->type = MfClassicType1k;
        }
        const uint16_t total_blocks = mf_classic_get_total_block_num(data->type);
        bool blocks_parsed = true;
        for(uint16_t i = 0; i < total_blocks; i++) {
            char key[16];
            snprintf(key, sizeof(key), "Block %u", i);
            if(!flipper_format_read_hex(ff, key, data->block[i].data, MF_CLASSIC_BLOCK_SIZE)) {
                blocks_parsed = false;
                break;
            }
            data->block_read_mask[i / 32] |= (1UL << (i % 32));
        }
        if(!blocks_parsed) break;
        /* The keys come from the sector trailers; mark them found. */
        for(uint8_t sector = 0; sector < mf_classic_get_total_sectors_num(data->type); sector++) {
            data->key_a_mask |= (1ULL << sector);
            data->key_b_mask |= (1ULL << sector);
        }
        parsed = true;
    } while(false);
    return parsed;
}

bool mf_classic_save(const MfClassicData* data, FlipperFormat* ff) {
    bool saved = false;
    do {
        if(!iso14443_3a_save(data->iso14443_3a_data, ff)) break;
        if(!flipper_format_write_comment(ff, "Mifare Classic specific data")) break;
        if(!flipper_format_write_string(ff, "Mifare Classic type", mf_classic_type_name(data->type)))
            break;
        const uint16_t total_blocks = mf_classic_get_total_block_num(data->type);
        bool blocks_saved = true;
        for(uint16_t i = 0; i < total_blocks; i++) {
            char key[16];
            snprintf(key, sizeof(key), "Block %u", i);
            if(!flipper_format_write_hex(ff, key, data->block[i].data, MF_CLASSIC_BLOCK_SIZE)) {
                blocks_saved = false;
                break;
            }
        }
        if(!blocks_saved) break;
        saved = true;
    } while(false);
    return saved;
}

bool mf_classic_is_equal(const MfClassicData* data, const MfClassicData* other) {
    return iso14443_3a_is_equal(data->iso14443_3a_data, other->iso14443_3a_data) &&
           data->type == other->type &&
           memcmp(data->block, other->block, sizeof(MfClassicBlock) * mf_classic_get_total_block_num(data->type)) ==
               0;
}

const char* mf_classic_get_device_name(const MfClassicData* data, NfcDeviceNameType name_type) {
    (void)name_type;
    switch(data->type) {
    case MfClassicTypeMini:
        return "Mifare Classic Mini 0.3k";
    case MfClassicType4k:
        return "Mifare Classic 4k";
    default:
        return "Mifare Classic 1k";
    }
}

const uint8_t* mf_classic_get_uid(const MfClassicData* data, size_t* uid_len) {
    return iso14443_3a_get_uid(data->iso14443_3a_data, uid_len);
}

bool mf_classic_set_uid(MfClassicData* data, const uint8_t* uid, size_t uid_len) {
    return iso14443_3a_set_uid(data->iso14443_3a_data, uid, uid_len);
}

Iso14443_3aData* mf_classic_get_base_data(const MfClassicData* data) {
    return data->iso14443_3a_data;
}

bool mf_classic_is_key_found(const MfClassicData* data, uint8_t sector_num, MfClassicKeyType key_type) {
    const uint64_t mask = key_type == MfClassicKeyTypeA ? data->key_a_mask : data->key_b_mask;
    return (mask & (1ULL << sector_num)) != 0;
}

void mf_classic_set_key_found(
    MfClassicData* data,
    uint8_t sector_num,
    MfClassicKeyType key_type,
    uint64_t key) {
    uint8_t key_arr[6];
    for(int i = 0; i < 6; i++) key_arr[i] = (uint8_t)(key >> ((5 - i) * 8));
    MfClassicSectorTrailer* sec_tr = mf_classic_get_sector_trailer_by_sector(data, sector_num);
    if(key_type == MfClassicKeyTypeA) {
        memcpy(sec_tr->key_a.data, key_arr, 6);
        data->key_a_mask |= (1ULL << sector_num);
    } else {
        memcpy(sec_tr->key_b.data, key_arr, 6);
        data->key_b_mask |= (1ULL << sector_num);
    }
}

void mf_classic_set_key_not_found(MfClassicData* data, uint8_t sector_num, MfClassicKeyType key_type) {
    if(key_type == MfClassicKeyTypeA) {
        data->key_a_mask &= ~(1ULL << sector_num);
    } else {
        data->key_b_mask &= ~(1ULL << sector_num);
    }
}

MfClassicKey mf_classic_get_key(const MfClassicData* data, uint8_t sector_num, MfClassicKeyType key_type) {
    MfClassicSectorTrailer* sec_tr = mf_classic_get_sector_trailer_by_sector(data, sector_num);
    return key_type == MfClassicKeyTypeA ? sec_tr->key_a : sec_tr->key_b;
}

bool mf_classic_is_block_read(const MfClassicData* data, uint8_t block_num) {
    return (data->block_read_mask[block_num / 32] & (1UL << (block_num % 32))) != 0;
}

void mf_classic_set_block_read(MfClassicData* data, uint8_t block_num, MfClassicBlock* block_data) {
    if(mf_classic_is_sector_trailer(block_num)) {
        /* Keep the keys that were found; only the access bytes come from the read. */
        memcpy(&data->block[block_num].data[6], &block_data->data[6], 4);
    } else {
        data->block[block_num] = *block_data;
    }
    data->block_read_mask[block_num / 32] |= (1UL << (block_num % 32));
}

bool mf_classic_is_sector_read(const MfClassicData* data, uint8_t sector_num) {
    const uint8_t first = mf_classic_get_first_block_num_of_sector(sector_num);
    const uint8_t count = mf_classic_get_blocks_num_in_sector(sector_num);
    for(uint8_t i = 0; i < count; i++) {
        if(!mf_classic_is_block_read(data, first + i)) return false;
    }
    return true;
}

void mf_classic_get_read_sectors_and_keys(
    const MfClassicData* data,
    uint8_t* sectors_read,
    uint8_t* keys_found) {
    const uint8_t total = mf_classic_get_total_sectors_num(data->type);
    uint8_t sectors = 0;
    uint8_t keys = 0;
    for(uint8_t i = 0; i < total; i++) {
        if(mf_classic_is_key_found(data, i, MfClassicKeyTypeA)) keys++;
        if(mf_classic_is_key_found(data, i, MfClassicKeyTypeB)) keys++;
        if(mf_classic_is_sector_read(data, i)) sectors++;
    }
    if(sectors_read) *sectors_read = sectors;
    if(keys_found) *keys_found = keys;
}

bool mf_classic_is_card_read(const MfClassicData* data) {
    const uint8_t total = mf_classic_get_total_sectors_num(data->type);
    for(uint8_t i = 0; i < total; i++) {
        if(!mf_classic_is_sector_read(data, i)) return false;
        if(!mf_classic_is_key_found(data, i, MfClassicKeyTypeA)) return false;
        if(!mf_classic_is_key_found(data, i, MfClassicKeyTypeB)) return false;
    }
    return true;
}
