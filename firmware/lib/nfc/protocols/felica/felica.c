#include "felica.h"

#include <furi.h>
#include <stdlib.h>
#include <string.h>

#define FELICA_PROTOCOL_NAME "FeliCa"

FelicaData* felica_alloc(void) {
    return calloc(1, sizeof(FelicaData));
}

void felica_free(FelicaData* data) {
    free(data);
}

void felica_reset(FelicaData* data) {
    memset(data, 0, sizeof(FelicaData));
}

void felica_copy(FelicaData* data, const FelicaData* other) {
    *data = *other;
}

bool felica_verify(FelicaData* data, const FuriString* device_type) {
    (void)data;
    return strcmp(furi_string_get_cstr(device_type), FELICA_PROTOCOL_NAME) == 0;
}

bool felica_load(FelicaData* data, FlipperFormat* ff, uint32_t version) {
    (void)version;
    bool parsed = false;
    do {
        if(!flipper_format_read_hex(ff, "IDm", data->idm.data, FELICA_IDM_SIZE)) break;
        if(!flipper_format_read_hex(ff, "PMm", data->pmm.data, FELICA_PMM_SIZE)) break;
        parsed = true;
    } while(false);
    return parsed;
}

bool felica_save(const FelicaData* data, FlipperFormat* ff) {
    bool saved = false;
    do {
        if(!flipper_format_write_comment(ff, FELICA_PROTOCOL_NAME " specific data")) break;
        if(!flipper_format_write_hex(ff, "IDm", data->idm.data, FELICA_IDM_SIZE)) break;
        if(!flipper_format_write_hex(ff, "PMm", data->pmm.data, FELICA_PMM_SIZE)) break;
        saved = true;
    } while(false);
    return saved;
}

bool felica_is_equal(const FelicaData* data, const FelicaData* other) {
    return memcmp(data, other, sizeof(FelicaData)) == 0;
}

const char* felica_get_device_name(const FelicaData* data, NfcDeviceNameType name_type) {
    (void)data;
    (void)name_type;
    return FELICA_PROTOCOL_NAME;
}

const uint8_t* felica_get_uid(const FelicaData* data, size_t* uid_len) {
    if(uid_len) *uid_len = FELICA_IDM_SIZE;
    return data->idm.data;
}

bool felica_set_uid(FelicaData* data, const uint8_t* uid, size_t uid_len) {
    if(uid_len != FELICA_IDM_SIZE) return false;
    memcpy(data->idm.data, uid, uid_len);
    return true;
}

FelicaData* felica_get_base_data(const FelicaData* data) {
    (void)data;
    furi_crash("felica has no base data");
    return NULL;
}

const char* felica_get_ic_name(const FelicaData* data) {
    (void)data;
    return "FeliCa";
}
