#pragma once

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Read the 8-byte ROM of a 1-Wire key (DS1990A and compatibles) touching the
 * contacts. Returns false if no key answered or the CRC did not match.
 */
bool furi_hal_ibutton_read_rom(uint8_t rom[8]);

#ifdef __cplusplus
}
#endif
