#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <one_wire/one_wire_host.h>

/* TM2004 (and RW2004) blanks (Flipper's lib/ibutton/protocols/blanks/tm2004.h):
 * true if every byte was programmed and read back. */

bool tm2004_write(OneWireHost* host, const uint8_t* data, size_t data_size);
