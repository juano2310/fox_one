#pragma once

#include <ibutton/ibutton_protocols.h>

/* Between the protocols and the worker: how many reader exchanges the
 * emulation has answered so far. It is counted in the 1-Wire interrupt,
 * where no callback into the app can run; the worker turns it into Flipper's
 * emulate callback from its thread. */
uint32_t ibutton_protocols_get_emulated_count(iButtonProtocols* protocols);
