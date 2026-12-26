#pragma once

#include "mf_classic.h"
#include <nfc/protocols/iso14443_3a/iso14443_3a_poller.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct MfClassicPoller MfClassicPoller;

typedef enum {
    MfClassicPollerEventTypeRequestMode,
    MfClassicPollerEventTypeRequestReadSector,
    MfClassicPollerEventTypeRequestKey,
    MfClassicPollerEventTypeNextSector,
    MfClassicPollerEventTypeDataUpdate,
    MfClassicPollerEventTypeFoundKeyA,
    MfClassicPollerEventTypeFoundKeyB,
    MfClassicPollerEventTypeKeyAttackStart,
    MfClassicPollerEventTypeKeyAttackStop,
    MfClassicPollerEventTypeKeyAttackNextSector,
    MfClassicPollerEventTypeCardDetected,
    MfClassicPollerEventTypeCardLost,
    MfClassicPollerEventTypeSuccess,
    MfClassicPollerEventTypeFail,
} MfClassicPollerEventType;

typedef enum {
    MfClassicPollerModeRead,
    MfClassicPollerModeWrite,
    MfClassicPollerModeDictAttackStandard,
    MfClassicPollerModeDictAttackCUID,
    MfClassicPollerModeDictAttackEnhanced,
} MfClassicPollerMode;

typedef struct {
    MfClassicPollerMode mode;
    const MfClassicData* data;
} MfClassicPollerEventDataRequestMode;

typedef struct {
    uint8_t sectors_read;
    uint8_t keys_found;
    uint8_t current_sector;
} MfClassicPollerEventDataUpdate;

typedef struct {
    MfClassicKey key;
    MfClassicKeyType key_type;
    bool key_provided;
} MfClassicPollerEventDataKeyRequest;

typedef struct {
    uint8_t sector_num;
    MfClassicKey key;
    MfClassicKeyType key_type;
    bool key_provided;
} MfClassicPollerEventDataReadSectorRequest;

typedef struct {
    uint8_t current_sector;
} MfClassicPollerEventDataDictAttackNextSector;

typedef struct {
    uint8_t current_sector;
} MfClassicPollerEventKeyAttackData;

typedef union {
    MfClassicError error;
    MfClassicPollerEventDataRequestMode poller_mode;
    MfClassicPollerEventDataKeyRequest key_request_data;
    MfClassicPollerEventDataUpdate data_update;
    MfClassicPollerEventDataReadSectorRequest read_sector_request_data;
    MfClassicPollerEventDataDictAttackNextSector next_sector_data;
    MfClassicPollerEventKeyAttackData key_attack_data;
} MfClassicPollerEventData;

typedef struct {
    MfClassicPollerEventType type;
    MfClassicPollerEventData* data;
} MfClassicPollerEvent;

MfClassicError mf_classic_poller_auth(
    MfClassicPoller* instance,
    uint8_t block_num,
    MfClassicKey* key,
    MfClassicKeyType key_type,
    MfClassicAuthContext* data,
    bool backdoor_auth);
MfClassicError mf_classic_poller_halt(MfClassicPoller* instance);
MfClassicError
    mf_classic_poller_read_block(MfClassicPoller* instance, uint8_t block_num, MfClassicBlock* data);
MfClassicError
    mf_classic_poller_write_block(MfClassicPoller* instance, uint8_t block_num, MfClassicBlock* data);

const MfClassicData* mf_classic_poller_get_data(const MfClassicPoller* instance);

#ifdef __cplusplus
}
#endif
