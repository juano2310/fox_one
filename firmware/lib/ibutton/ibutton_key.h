#pragma once

#include <stddef.h>

#include "protocols/protocol_common.h"

#ifdef __cplusplus
extern "C" {
#endif

/* A key: which protocol, and that protocol's data (Flipper's
 * lib/ibutton/ibutton_key.h). Allocate it with
 * ibutton_protocols_get_max_data_size(). */

typedef struct iButtonKey iButtonKey;

iButtonKey* ibutton_key_alloc(size_t data_size);
void ibutton_key_free(iButtonKey* key);
iButtonProtocolId ibutton_key_get_protocol_id(const iButtonKey* key);
void ibutton_key_set_protocol_id(iButtonKey* key, iButtonProtocolId protocol_id);
/** No protocol, data zeroed. */
void ibutton_key_reset(iButtonKey* key);

/* Flipper's ibutton_key_i.h */
iButtonProtocolData* ibutton_key_get_protocol_data(const iButtonKey* key);
size_t ibutton_key_get_protocol_data_size(const iButtonKey* key);

#ifdef __cplusplus
}
#endif
