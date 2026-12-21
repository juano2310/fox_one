#pragma once

#include <nfc/protocols/iso14443_3a/iso14443_3a_poller.h>
#include "iso14443_4a.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct Iso14443_4aPoller Iso14443_4aPoller;

typedef enum {
    Iso14443_4aPollerEventTypeError,
    Iso14443_4aPollerEventTypeReady,
} Iso14443_4aPollerEventType;

typedef union {
    Iso14443_4aError error;
} Iso14443_4aPollerEventData;

typedef struct {
    Iso14443_4aPollerEventType type;
    Iso14443_4aPollerEventData* data;
} Iso14443_4aPollerEvent;

/** One ISO-DEP block exchange: `tx_buffer` is the INF field, the response is in
 * `rx_buffer`. The PN532 (InDataExchange) runs the block protocol. */
Iso14443_4aError iso14443_4a_poller_send_block(
    Iso14443_4aPoller* instance,
    const BitBuffer* tx_buffer,
    BitBuffer* rx_buffer);

/* The PN532 hides I/R/S-block framing, so these behave like send_block or are
 * accepted no-ops; kept so ports build. */
Iso14443_4aError iso14443_4a_poller_send_chain_block(
    Iso14443_4aPoller* instance,
    const BitBuffer* tx_buffer,
    BitBuffer* rx_buffer);
Iso14443_4aError iso14443_4a_poller_send_receive_ready_block(
    Iso14443_4aPoller* instance,
    bool acknowledged,
    const BitBuffer* tx_buffer,
    BitBuffer* rx_buffer);
Iso14443_4aError iso14443_4a_poller_send_supervisory_block(
    Iso14443_4aPoller* instance,
    bool deselect,
    const BitBuffer* tx_buffer,
    BitBuffer* rx_buffer);
Iso14443_4aError iso14443_4a_poller_halt(Iso14443_4aPoller* instance);
Iso14443_4aError iso14443_4a_poller_read_ats(Iso14443_4aPoller* instance, Iso14443_4aAtsData* data);

const Iso14443_4aData* iso14443_4a_poller_get_data(const Iso14443_4aPoller* instance);

#ifdef __cplusplus
}
#endif
