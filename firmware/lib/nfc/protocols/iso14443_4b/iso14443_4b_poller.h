#pragma once

#include "iso14443_4b.h"
#include <nfc/nfc.h>
#include <nfc/nfc_poller.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct Iso14443_4bPoller Iso14443_4bPoller;

typedef enum {
    Iso14443_4bPollerEventTypeError,
    Iso14443_4bPollerEventTypeReady,
} Iso14443_4bPollerEventType;

typedef union {
    Iso14443_4bError error;
} Iso14443_4bPollerEventData;

typedef struct {
    Iso14443_4bPollerEventType type;
    Iso14443_4bPollerEventData* data;
} Iso14443_4bPollerEvent;

/** One ISO-DEP block exchange (the PN532 runs the block protocol). */
Iso14443_4bError iso14443_4b_poller_send_block(
    Iso14443_4bPoller* instance,
    const BitBuffer* tx_buffer,
    BitBuffer* rx_buffer);
Iso14443_4bError iso14443_4b_poller_halt(Iso14443_4bPoller* instance);

const Iso14443_4bData* iso14443_4b_poller_get_data(const Iso14443_4bPoller* instance);

#ifdef __cplusplus
}
#endif
