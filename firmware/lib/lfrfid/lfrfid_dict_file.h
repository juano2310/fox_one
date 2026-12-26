#pragma once

#include <toolbox/protocols/protocol_dict.h>

#include "protocols/lfrfid_protocols.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Flipper's .rfid file (lib/lfrfid/lfrfid_dict_file.h):
 *   Filetype: Flipper RFID key
 *   Version: 1
 *   Key type: <protocol name>
 *   Data: <data, hex>
 * Paths are as the storage service resolves them on Fox One (/ext/...). The
 * pre-2022 "I40134" key type is not converted. */

bool lfrfid_dict_file_save(ProtocolDict* dict, ProtocolId protocol, const char* filename);
ProtocolId lfrfid_dict_file_load(ProtocolDict* dict, const char* filename);

#ifdef __cplusplus
}
#endif
