#pragma once

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    NfcDeviceNameTypeFull,
    NfcDeviceNameTypeShort,
} NfcDeviceNameType;

/** Protocol data (Iso14443_3aData, MfClassicData...), by pointer. */
typedef void NfcDeviceData;

#ifdef __cplusplus
}
#endif
