#pragma once

#include <toolbox/bit_buffer.h>
#include <flipper_format/flipper_format.h>
#include <core/string.h>
#include <nfc/protocols/nfc_device_base.h>

#ifdef __cplusplus
extern "C" {
#endif

#define FELICA_IDM_SIZE (8)
#define FELICA_PMM_SIZE (8)
#define FELICA_DATA_BLOCK_SIZE (16)

typedef enum {
    FelicaErrorNone,
    FelicaErrorNotPresent,
    FelicaErrorColResFailed,
    FelicaErrorProtocol,
    FelicaErrorTimeout,
} FelicaError;

typedef struct {
    uint8_t data[FELICA_IDM_SIZE];
} FelicaIDm;

typedef struct {
    uint8_t data[FELICA_PMM_SIZE];
} FelicaPMm;

typedef struct {
    FelicaIDm idm;
    FelicaPMm pmm;
} FelicaData;

FelicaData* felica_alloc(void);
void felica_free(FelicaData* data);
void felica_reset(FelicaData* data);
void felica_copy(FelicaData* data, const FelicaData* other);
bool felica_verify(FelicaData* data, const FuriString* device_type);
bool felica_load(FelicaData* data, FlipperFormat* ff, uint32_t version);
bool felica_save(const FelicaData* data, FlipperFormat* ff);
bool felica_is_equal(const FelicaData* data, const FelicaData* other);
const char* felica_get_device_name(const FelicaData* data, NfcDeviceNameType name_type);
const uint8_t* felica_get_uid(const FelicaData* data, size_t* uid_len);
bool felica_set_uid(FelicaData* data, const uint8_t* uid, size_t uid_len);
FelicaData* felica_get_base_data(const FelicaData* data);
const char* felica_get_ic_name(const FelicaData* data);

#ifdef __cplusplus
}
#endif
