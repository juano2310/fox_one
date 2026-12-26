#pragma once

#include "mf_ultralight.h"
#include <nfc/protocols/iso14443_3a/iso14443_3a_poller.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct MfUltralightPoller MfUltralightPoller;

typedef enum {
    MfUltralightPollerEventTypeRequestMode,
    MfUltralightPollerEventTypeAuthRequest,
    MfUltralightPollerEventTypeAuthSuccess,
    MfUltralightPollerEventTypeAuthFailed,
    MfUltralightPollerEventTypeReadSuccess,
    MfUltralightPollerEventTypeReadFailed,
    MfUltralightPollerEventTypeRequestWriteData,
    MfUltralightPollerEventTypeCardMismatch,
    MfUltralightPollerEventTypeCardLocked,
    MfUltralightPollerEventTypeWriteSuccess,
    MfUltralightPollerEventTypeWriteFail,
    MfUltralightPollerEventTypeRequestKey,
} MfUltralightPollerEventType;

typedef enum {
    MfUltralightPollerModeRead,
    MfUltralightPollerModeWrite,
    MfUltralightPollerModeDictAttack,
} MfUltralightPollerMode;

typedef struct {
    MfUltralightAuthPassword password;
    MfUltralightAuthPack pack;
    bool auth_success;
    bool skip_auth;
} MfUltralightPollerAuthContext;

typedef union {
    MfUltralightPollerAuthContext auth_context;
    MfUltralightError error;
    const MfUltralightData* write_data;
    MfUltralightPollerMode poller_mode;
} MfUltralightPollerEventData;

typedef struct {
    MfUltralightPollerEventType type;
    MfUltralightPollerEventData* data;
} MfUltralightPollerEvent;

MfUltralightError
    mf_ultralight_poller_auth_pwd(MfUltralightPoller* instance, MfUltralightPollerAuthContext* data);
MfUltralightError mf_ultralight_poller_read_page(
    MfUltralightPoller* instance,
    uint8_t start_page,
    MfUltralightPageReadCommandData* data);
MfUltralightError mf_ultralight_poller_write_page(
    MfUltralightPoller* instance,
    uint8_t page,
    const MfUltralightPage* data);
MfUltralightError
    mf_ultralight_poller_read_version(MfUltralightPoller* instance, MfUltralightVersion* data);
MfUltralightError
    mf_ultralight_poller_read_signature(MfUltralightPoller* instance, MfUltralightSignature* data);
MfUltralightError mf_ultralight_poller_read_counter(
    MfUltralightPoller* instance,
    uint8_t counter_num,
    MfUltralightCounter* data);
MfUltralightError mf_ultralight_poller_read_tearing_flag(
    MfUltralightPoller* instance,
    uint8_t tearing_flag_num,
    MfUltralightTearingFlag* data);

const MfUltralightData* mf_ultralight_poller_get_data(const MfUltralightPoller* instance);

#ifdef __cplusplus
}
#endif
