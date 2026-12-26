#pragma once

/* Flipper's external CC1101 module plugs into the GPIO header, which Fox One
 * does not have. The name is here so apps that ask for it compile; the
 * registry has no such device and subghz_devices_get_by_name() returns NULL,
 * after which apps fall back to "cc1101_int". */

#define SUBGHZ_DEVICE_CC1101_EXT_NAME "cc1101_ext"
