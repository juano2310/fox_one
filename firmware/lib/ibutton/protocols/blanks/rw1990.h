#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <one_wire/one_wire_host.h>

/* RW1990 rewritable DS1990 blanks, both generations (Flipper's
 * lib/ibutton/protocols/blanks/rw1990.h). Each writes the ROM, then reads it
 * back: true only if the blank now answers with `data`. */

bool rw1990_write_v1(OneWireHost* host, const uint8_t* data, size_t data_size);
bool rw1990_write_v2(OneWireHost* host, const uint8_t* data, size_t data_size);
