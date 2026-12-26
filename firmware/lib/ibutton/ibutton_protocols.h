#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "ibutton_key.h"
#include "protocols/protocol_common.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Flipper's iButton protocol list (lib/ibutton/ibutton_protocols.h), with
 * Flipper's ids: DS1990, DS1992, DS1996, DS1971, DSGeneric (the Dallas
 * group), then Cyfral and Metakom.
 *
 * On Fox One:
 * - DS1990 reads, writes to RW1990 (both generations), RW2004 and TM2004
 *   blanks, and is emulated (READ ROM and SEARCH ROM);
 * - other Dallas keys read as DSGeneric (their ROM; memory is not read),
 *   which emulates like a DS1990 and has no write;
 * - DS1992, DS1996, DS1971, Cyfral and Metakom are known by name only:
 *   their files do not load (memory dumps and the analogue Cyfral/Metakom
 *   keys need hardware paths Fox One does not have).
 *
 * The implementation needs furi and the HAL and is compiled with the
 * applications (applications/drivers/ibutton/ibutton_protocols.c). */

typedef struct FuriString FuriString;
typedef struct iButtonProtocols iButtonProtocols;

iButtonProtocols* ibutton_protocols_alloc(void);
void ibutton_protocols_free(iButtonProtocols* protocols);
uint32_t ibutton_protocols_get_protocol_count(void);
size_t ibutton_protocols_get_max_data_size(iButtonProtocols* protocols);
iButtonProtocolId ibutton_protocols_get_id_by_name(iButtonProtocols* protocols, const char* name);
const char* ibutton_protocols_get_manufacturer(iButtonProtocols* protocols, iButtonProtocolId id);
const char* ibutton_protocols_get_name(iButtonProtocols* protocols, iButtonProtocolId id);
uint32_t ibutton_protocols_get_features(iButtonProtocols* protocols, iButtonProtocolId id);

/** Read a key touching the contacts into `key`. */
bool ibutton_protocols_read(iButtonProtocols* protocols, iButtonKey* key);
/** Write the key's ID to a blank touching the contacts. */
bool ibutton_protocols_write_id(iButtonProtocols* protocols, iButtonKey* key);
/** Copy a key to the same kind of key: not supported (false). */
bool ibutton_protocols_write_copy(iButtonProtocols* protocols, iButtonKey* key);
/** Answer readers as this key until emulate_stop. */
void ibutton_protocols_emulate_start(iButtonProtocols* protocols, iButtonKey* key);
void ibutton_protocols_emulate_stop(iButtonProtocols* protocols, iButtonKey* key);

/** Flipper's .ibtn file (format 2 on save; formats 1 and 2 on load). */
bool ibutton_protocols_save(iButtonProtocols* protocols, const iButtonKey* key, const char* file_name);
bool ibutton_protocols_load(iButtonProtocols* protocols, iButtonKey* key, const char* file_name);

void ibutton_protocols_render_uid(iButtonProtocols* protocols, const iButtonKey* key, FuriString* result);
void ibutton_protocols_render_data(iButtonProtocols* protocols, const iButtonKey* key, FuriString* result);
void ibutton_protocols_render_brief_data(iButtonProtocols* protocols, const iButtonKey* key, FuriString* result);
void ibutton_protocols_render_error(iButtonProtocols* protocols, const iButtonKey* key, FuriString* result);

bool ibutton_protocols_is_valid(iButtonProtocols* protocols, const iButtonKey* key);
bool ibutton_protocols_is_writable(iButtonProtocols* protocols, const iButtonKey* key);
void ibutton_protocols_get_editable_data(iButtonProtocols* protocols, const iButtonKey* key, iButtonEditableData* editable);
void ibutton_protocols_apply_edits(iButtonProtocols* protocols, const iButtonKey* key);

#ifdef __cplusplus
}
#endif
